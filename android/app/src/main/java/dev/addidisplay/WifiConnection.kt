package dev.addidisplay

import android.content.Context
import android.net.wifi.WifiManager
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Base64
import org.json.JSONObject
import java.io.DataInputStream
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.NetworkInterface
import java.net.Socket
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.security.KeyStore
import java.security.MessageDigest
import java.security.cert.X509Certificate
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLSocket
import javax.net.ssl.TrustManager
import javax.net.ssl.X509TrustManager

object WifiCredentials {
    private const val alias="addiDisplay.wifi.v1"
    private fun key():SecretKey {
        val store=KeyStore.getInstance("AndroidKeyStore").apply {load(null)}
        (store.getKey(alias,null) as? SecretKey)?.let {return it}
        return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES,"AndroidKeyStore").apply {
            init(KeyGenParameterSpec.Builder(alias,KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).build())
        }.generateKey()
    }
    fun save(context:Context,pairing:WifiPairing){
        val cipher=Cipher.getInstance("AES/GCM/NoPadding").apply {init(Cipher.ENCRYPT_MODE,key())}
        val encrypted=cipher.doFinal(pairing.code().toByteArray(Charsets.UTF_8))
        val data=byteArrayOf(cipher.iv.size.toByte())+cipher.iv+encrypted
        check(context.getSharedPreferences("wifi",0).edit().putString("paired",Base64.encodeToString(data,Base64.NO_WRAP)).commit()){"Could not save Wi-Fi pairing"}
    }
    fun load(context:Context):WifiPairing? {
        val stored=context.getSharedPreferences("wifi",0).getString("paired",null)?:return null
        return try{
            val bytes=Base64.decode(stored,Base64.NO_WRAP);val count=bytes[0].toInt() and 255
            require(count==12&&bytes.size>count+17)
            val cipher=Cipher.getInstance("AES/GCM/NoPadding").apply {init(Cipher.DECRYPT_MODE,key(),GCMParameterSpec(128,bytes.copyOfRange(1,count+1)))}
            WifiPairing.parse(cipher.doFinal(bytes.copyOfRange(count+1,bytes.size)).toString(Charsets.UTF_8))
        }catch(_:Exception){null}
    }
    fun forget(context:Context){context.getSharedPreferences("wifi",0).edit().clear().apply()}
}

object WifiConnection {
    data class Session(val connection:StreamConnection,val token:String,val divisor:Int,val fps:Int)
    fun open(appContext:Context,pairing:WifiPairing,model:String,pending:(Socket?)->Unit):Session {
        // The out-of-band QR pins the exact self-signed PC certificate. Public
        // CA/hostname trust cannot authenticate this private local identity.
        val trust=object:X509TrustManager {
            override fun getAcceptedIssuers()=emptyArray<X509Certificate>()
            override fun checkClientTrusted(chain:Array<X509Certificate>,authType:String){throw java.security.cert.CertificateException("Client certificate unsupported")}
            override fun checkServerTrusted(chain:Array<X509Certificate>,authType:String){
                if(chain.isEmpty())throw java.security.cert.CertificateException("Missing PC certificate")
                chain[0].checkValidity()
                if(!MessageDigest.isEqual(MessageDigest.getInstance("SHA-256").digest(chain[0].encoded),WifiPairing.decodeHex(pairing.pin)))
                    throw java.security.cert.CertificateException("PC identity changed. Scan its new pairing QR.")
            }
        }
        val context=SSLContext.getInstance("TLS").apply {init(null,arrayOf<TrustManager>(trust),null)}
        val socket=context.socketFactory.createSocket() as SSLSocket
        pending(socket)
        var wifiLock:WifiManager.WifiLock?=null
        try{
            // Avoid Wi-Fi power-save batching during this foreground stream.
            // Android activates this mode only while the screen/app are active.
            // Devices that reject the hint can still use the encrypted stream.
            wifiLock=try{appContext.applicationContext.getSystemService(WifiManager::class.java)
                .createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY,"addiDisplay:stream").apply {
                    setReferenceCounted(false);acquire()
                }}catch(error:RuntimeException){android.util.Log.w("addiDisplay","Low-latency Wi-Fi mode unavailable",error);null}
            socket.enabledProtocols=socket.supportedProtocols.filter {it=="TLSv1.2"||it=="TLSv1.3"}.toTypedArray()
            socket.tcpNoDelay=true;socket.soTimeout=8000;socket.receiveBufferSize=65536
            socket.connect(InetSocketAddress(pairing.host,pairing.port),5000);socket.startHandshake()
            val name=model.ifEmpty {"Android"}.toByteArray(Charsets.UTF_8).take(128).toByteArray()
            val auth=ByteBuffer.allocate(38+name.size).order(ByteOrder.LITTLE_ENDIAN)
                .put("ADW1".toByteArray(Charsets.US_ASCII)).put(pairing.keyBytes()).putShort(name.size.toShort()).put(name).array()
            val output=socket.outputStream;output.write(auth);output.flush();auth.fill(0)
            val input=DataInputStream(socket.inputStream)
            when(input.readUnsignedByte()){
                0->{}
                1->error("The PC is streaming to another device. Disconnect it first.")
                2->error("Pairing was reset on the PC. Scan its new pairing QR.")
                else->error("Incompatible Wi-Fi server. Update both apps.")
            }
            val prelude=ByteArray(40);input.readFully(prelude);val b=ByteBuffer.wrap(prelude).order(ByteOrder.LITTLE_ENDIAN)
            val token=prelude.copyOfRange(0,32).toString(Charsets.US_ASCII);b.position(32);val divisor=b.int;val fps=b.int
            require(token.length==32&&token.all {it in "0123456789abcdefABCDEF"}&&divisor in StreamProfile.divisors&&fps in StreamProfile.targets){"Invalid Wi-Fi session target"}
            socket.soTimeout=10000
            val sessionLock=wifiLock
            return Session(StreamConnection(input,output,"wifi-tls"){
                try{socket.close()}finally{if(sessionLock?.isHeld==true)sessionLock.release()}
            },token,divisor,fps)
        }catch(error:Exception){try{socket.close()}finally{if(wifiLock?.isHeld==true)wifiLock.release()};throw error}
        finally{pending(null)}
    }
}

object WifiDiscovery {
    data class Pc(val id:String,val name:String,val host:String,val port:Int)
    fun find(targetId:String? = null):List<Pc> {
        val found=linkedMapOf<String,Pc>()
        DatagramSocket().use {socket->
            socket.broadcast=true;socket.soTimeout=300
            val request="ADDI_WIFI_DISCOVER_V1".toByteArray(Charsets.US_ASCII)
            val addresses=linkedSetOf(InetAddress.getByName("255.255.255.255"))
            NetworkInterface.getNetworkInterfaces()?.toList()?.filter {it.isUp&&!it.isLoopback}?.forEach {network->network.interfaceAddresses.mapNotNull {it.broadcast}.forEach {addresses.add(it)}}
            for(address in addresses)try{socket.send(DatagramPacket(request,request.size,address,27185))}catch(_:Exception){}
            val deadline=System.nanoTime()+2_000_000_000L
            while(System.nanoTime()<deadline){
                try{
                    val packet=DatagramPacket(ByteArray(1024),1024);socket.receive(packet)
                    val data=JSONObject(packet.data.copyOf(packet.length).toString(Charsets.UTF_8))
                    val id=data.getString("id");val port=data.getInt("port");val host=packet.address.hostAddress?:continue
                    if(data.optString("service")!="addiDisplay"||data.optInt("version")!=1||!id.matches(Regex("[0-9a-f]{32}"))||port !in 1..65535||!WifiPairing.validAddress(host))continue
                    val pc=Pc(id,data.optString("name","Windows PC").filterNot {it.isISOControl()}.take(64),host,port)
                    if(targetId==id)return listOf(pc)
                    if(targetId==null)found[id]=pc
                }catch(_:java.net.SocketTimeoutException){}catch(_:Exception){}
            }
        }
        return found.values.toList()
    }
}
