using System.Buffers.Binary;
using System.Collections.Concurrent;
using System.IO;
using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace AddiDisplay.Server;

// LAN TLS terminates here. Only authenticated sessions can reach the native
// encoder's private loopback socket. Each direction has one bounded copy buffer.
public sealed class WifiServer : IAsyncDisposable {
    public const int Port=27184,DiscoveryPort=27185;
    public const string DiscoveryRequest="ADDI_WIFI_DISCOVER_V1";
    private readonly WifiIdentity identity;
    private readonly int nativePort,divisor,fps;
    private readonly string token;
    private readonly Action<string,string?> notify;
    private readonly CancellationTokenSource stop=new();
    private readonly TcpListener listener;
    private readonly UdpClient? discovery;
    private readonly ConcurrentDictionary<long,Task> clients=new();
    private readonly Task accepting,discovering;
    private int active,workers,disposed;
    private long nextClient;
    public int ListeningPort=>((IPEndPoint)listener.LocalEndpoint).Port;
    public int? ListeningDiscoveryPort=>discovery==null?null:((IPEndPoint)discovery.Client.LocalEndPoint!).Port;
    public WifiServer(WifiIdentity identity,int nativePort,string token,int divisor,int fps,Action<string,string?> notify,
                      IPAddress? address=null,int port=Port,bool advertise=true,int discoveryPort=DiscoveryPort){
        if(token.Length!=32||token.Any(c=>!Uri.IsHexDigit(c))||nativePort is <1 or >65535||divisor is not (1 or 2 or 4)||fps is not (60 or 90 or 120))throw new ArgumentException("Invalid Wi-Fi stream target");
        this.identity=identity;this.nativePort=nativePort;this.token=token;this.divisor=divisor;this.fps=fps;this.notify=notify;
        listener=new TcpListener(address??IPAddress.Any,port);listener.Server.ExclusiveAddressUse=true;
        try{
            listener.Start(8);
            if(advertise)discovery=new UdpClient(new IPEndPoint(address??IPAddress.Any,discoveryPort));
        }catch{listener.Stop();discovery?.Dispose();stop.Dispose();throw;}
        accepting=AcceptAsync();discovering=discovery==null?Task.CompletedTask:DiscoverAsync();
    }
    private async Task AcceptAsync(){
        try{while(!stop.IsCancellationRequested){
            var client=await listener.AcceptTcpClientAsync(stop.Token);
            // Bound both pre-authentication work and the number of TLS handshakes.
            if(Interlocked.Increment(ref workers)>4){Interlocked.Decrement(ref workers);client.Dispose();continue;}
            long id=Interlocked.Increment(ref nextClient);
            var task=HandleAsync(client);clients[id]=task;
            _=task.ContinueWith(_=>{clients.TryRemove(id,out var ignored);Interlocked.Decrement(ref workers);},TaskScheduler.Default);
        }}catch(OperationCanceledException){}catch(SocketException)when(stop.IsCancellationRequested){}catch(ObjectDisposedException)when(stop.IsCancellationRequested){}
    }
    private async Task DiscoverAsync(){
        try{while(!stop.IsCancellationRequested){
            var request=await discovery!.ReceiveAsync(stop.Token);
            if(!request.Buffer.AsSpan().SequenceEqual(Encoding.ASCII.GetBytes(DiscoveryRequest)))continue;
            var reply=JsonSerializer.SerializeToUtf8Bytes(new {service="addiDisplay",version=1,id=identity.Id,name=Environment.MachineName,port=ListeningPort});
            await discovery.SendAsync(reply,request.RemoteEndPoint,stop.Token);
        }}catch(OperationCanceledException){}catch(SocketException)when(stop.IsCancellationRequested){}catch(ObjectDisposedException)when(stop.IsCancellationRequested){}
        catch(Exception){notify("discovery-unavailable",null);}
    }
    private async Task HandleAsync(TcpClient remote){
        bool ownsSession=false;
        using(remote)using(var secure=new SslStream(remote.GetStream(),false)){
            try{
                remote.NoDelay=true;remote.SendBufferSize=32768;remote.ReceiveBufferSize=32768;
                using(var handshake=CancellationTokenSource.CreateLinkedTokenSource(stop.Token)){
                    handshake.CancelAfter(TimeSpan.FromSeconds(8));
                    await secure.AuthenticateAsServerAsync(new SslServerAuthenticationOptions {
                        ServerCertificate=identity.Certificate,EnabledSslProtocols=SslProtocols.Tls12|SslProtocols.Tls13,
                        CertificateRevocationCheckMode=System.Security.Cryptography.X509Certificates.X509RevocationMode.NoCheck
                    },handshake.Token);
                    byte[] auth=new byte[38];await secure.ReadExactlyAsync(auth,handshake.Token);
                    int nameLength=BinaryPrimitives.ReadUInt16LittleEndian(auth.AsSpan(36));
                    bool boundedName=nameLength is >0 and <=128;
                    bool valid=auth.AsSpan(0,4).SequenceEqual("ADW1"u8)&&CryptographicOperations.FixedTimeEquals(auth.AsSpan(4,32),identity.Key);
                    CryptographicOperations.ZeroMemory(auth.AsSpan(4,32));
                    if(!boundedName){await secure.WriteAsync(new byte[]{2},handshake.Token);return;}
                    byte[] nameBytes=new byte[nameLength];await secure.ReadExactlyAsync(nameBytes,handshake.Token);
                    // Drain the bounded request before closing. Closing with its
                    // fragmented model name unread can reset TCP and lose status 2.
                    if(!valid){await secure.WriteAsync(new byte[]{2},handshake.Token);return;}
                    string name=new string(Encoding.UTF8.GetString(nameBytes).Where(c=>!char.IsControl(c)).Take(64).ToArray());
                    if(Interlocked.CompareExchange(ref active,1,0)!=0){await secure.WriteAsync(new byte[]{1},handshake.Token);return;}
                    ownsSession=true;
                    using var local=new TcpClient {NoDelay=true,SendBufferSize=32768,ReceiveBufferSize=32768};
                    await local.ConnectAsync(IPAddress.Loopback,nativePort,handshake.Token);
                    byte[] prelude=new byte[41];Encoding.ASCII.GetBytes(token).CopyTo(prelude,1);
                    BinaryPrimitives.WriteUInt32LittleEndian(prelude.AsSpan(33),(uint)divisor);BinaryPrimitives.WriteUInt32LittleEndian(prelude.AsSpan(37),(uint)fps);
                    await secure.WriteAsync(prelude,handshake.Token);await secure.FlushAsync(handshake.Token);
                    notify("connected",string.IsNullOrWhiteSpace(name)?"Android device":name);
                    using var session=CancellationTokenSource.CreateLinkedTokenSource(stop.Token);
                    var outgoing=CopyAsync(local.GetStream(),secure,session.Token);
                    var incoming=CopyAsync(secure,local.GetStream(),session.Token);
                    await Task.WhenAny(outgoing,incoming);session.Cancel();local.Close();
                    try{await Task.WhenAll(outgoing,incoming);}catch(OperationCanceledException){}catch(IOException){}catch(ObjectDisposedException){}catch(SocketException){}
                }
            }catch(OperationCanceledException){}catch(IOException){}catch(AuthenticationException){}catch(SocketException){}catch(ObjectDisposedException){}
            catch(Exception){notify("connection-error",null);}
            finally{if(ownsSession){Interlocked.Exchange(ref active,0);if(!stop.IsCancellationRequested)notify("disconnected",null);}}
        }
    }
    private static async Task CopyAsync(Stream source,Stream destination,CancellationToken stopping){
        byte[] buffer=new byte[32768];
        while(true){
            int read=await source.ReadAsync(buffer,stopping);if(read==0)return;
            using var deadline=CancellationTokenSource.CreateLinkedTokenSource(stopping);deadline.CancelAfter(TimeSpan.FromSeconds(5));
            await destination.WriteAsync(buffer.AsMemory(0,read),deadline.Token);
        }
    }
    public async ValueTask DisposeAsync(){
        if(Interlocked.Exchange(ref disposed,1)!=0)return;
        stop.Cancel();listener.Stop();discovery?.Dispose();
        try{await Task.WhenAll(accepting,discovering);}catch(OperationCanceledException){}
        try{await Task.WhenAll(clients.Values).WaitAsync(TimeSpan.FromSeconds(10));}catch(TimeoutException){}
        stop.Dispose();
    }
}
