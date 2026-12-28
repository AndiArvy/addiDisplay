package dev.addidisplay;

import java.net.URI;
import java.util.HashMap;
import java.util.Map;
import java.util.Locale;

/** The complete out-of-band credential. Never include this object in logs. */
public final class WifiPairing {
    public final String host, id, pin, key;
    public final int port;
    private WifiPairing(String host,int port,String id,String pin,String key){this.host=host;this.port=port;this.id=id;this.pin=pin;this.key=key;}
    public static boolean validAddress(String host){
        if(host==null||!host.matches("[0-9]{1,3}(\\.[0-9]{1,3}){3}"))return false;
        String[] parts=host.split("\\.");
        for(String part:parts)if(Integer.parseInt(part)>255||(part.length()>1&&part.charAt(0)=='0'))return false;
        int first=Integer.parseInt(parts[0]);return first>0&&first<224&&!host.equals("255.255.255.255");
    }
    public static WifiPairing parse(String source){
        if(source==null||source.length()>1024)throw new IllegalArgumentException("Invalid pairing code. Scan the QR shown by this PC.");
        try{
            URI uri=new URI(source.trim());
            if(!"addidisplay".equals(uri.getScheme())||!"pair".equals(uri.getHost())||uri.getPort()!=-1||uri.getUserInfo()!=null||uri.getFragment()!=null||!(uri.getPath()==null||uri.getPath().isEmpty()))throw new IllegalArgumentException();
            Map<String,String> fields=new HashMap<>();
            for(String field:uri.getRawQuery().split("&",-1)){
                String[] pair=field.split("=",-1);if(pair.length!=2||fields.put(pair[0],pair[1])!=null)throw new IllegalArgumentException();
            }
            String host=fields.get("host"),id=fields.get("id"),pin=fields.get("pin"),key=fields.get("key");
            int port=Integer.parseInt(fields.get("port"));
            if(fields.size()!=6||!"1".equals(fields.get("v"))||!validAddress(host)||port<1||port>65535||!hex(id,32)||!hex(pin,64)||!hex(key,64))throw new IllegalArgumentException();
            return new WifiPairing(host,port,id.toLowerCase(Locale.ROOT),pin.toLowerCase(Locale.ROOT),key.toLowerCase(Locale.ROOT));
        }catch(Exception error){throw new IllegalArgumentException("Invalid pairing code. Scan the QR shown by this PC.");}
    }
    private static boolean hex(String value,int length){return value!=null&&value.length()==length&&value.matches("[0-9a-fA-F]+");}
    public WifiPairing withHost(String address){return withEndpoint(address,port);}
    public WifiPairing withEndpoint(String address,int selectedPort){
        if(!validAddress(address))throw new IllegalArgumentException("Enter the PC's IPv4 address, for example 192.168.1.10");
        if(selectedPort<1||selectedPort>65535)throw new IllegalArgumentException("Invalid PC port");
        return new WifiPairing(address,selectedPort,id,pin,key);
    }
    // Discovery supplies an endpoint, never replacement trust credentials.
    public WifiPairing forDiscoveredPc(String pcId,String address,int selectedPort){return id.equals(pcId)?withEndpoint(address,selectedPort):null;}
    // Try the supplied address first. Alternate discovery and direct retries so a
    // missing or unusable broadcast reply cannot replace the saved route.
    public static boolean shouldDiscover(int failures){return failures==1||failures==3;}
    public WifiPairing retryEndpoint(String pcId,String address,int selectedPort){
        if(!id.equals(pcId)||!validAddress(address)||selectedPort<1||selectedPort>65535)return this;
        if(host.equals(address)&&port==selectedPort)return this;
        return withEndpoint(address,selectedPort);
    }
    public byte[] keyBytes(){return decodeHex(key);}
    public static byte[] decodeHex(String value){byte[] result=new byte[value.length()/2];for(int i=0;i<result.length;i++)result[i]=(byte)Integer.parseInt(value.substring(i*2,i*2+2),16);return result;}
    public String code(){return "addidisplay://pair?v=1&host="+host+"&port="+port+"&id="+id+"&pin="+pin+"&key="+key;}
    @Override public String toString(){return host+":"+port+" (paired PC)";}
}
