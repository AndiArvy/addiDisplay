using System.Buffers.Binary;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Security;
using System.Net.Sockets;
using System.Security.Authentication;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using AddiDisplay.Server;
using QRCoder;

internal static class Program {
    private static int checks;
    private static void Check(bool value,string message){if(!value)throw new Exception(message);checks++;}
    private static async Task<SslStream> Client(WifiIdentity identity,int port,string? pin=null,SslProtocols protocols=SslProtocols.Tls12|SslProtocols.Tls13){
        var socket=new TcpClient {NoDelay=true};
        try{
            await socket.ConnectAsync(IPAddress.Loopback,port);
            var stream=new SslStream(socket.GetStream(),false,(_,certificate,_,_)=>certificate!=null&&Convert.ToHexString(SHA256.HashData(certificate.GetRawCertData())).Equals(pin??identity.Pin,StringComparison.OrdinalIgnoreCase));
            await stream.AuthenticateAsClientAsync(new SslClientAuthenticationOptions {TargetHost="addiDisplay",EnabledSslProtocols=protocols});
            return stream;
        }catch{socket.Dispose();throw;}
    }
    private static async Task<byte[]> Authenticate(SslStream client,byte[] key){
        var name=Encoding.UTF8.GetBytes("Test device\n");byte[] auth=new byte[38+name.Length];"ADW1"u8.CopyTo(auth);key.CopyTo(auth,4);
        BinaryPrimitives.WriteUInt16LittleEndian(auth.AsSpan(36),(ushort)name.Length);name.CopyTo(auth,38);
        // Deliberate fragmentation: the server must accumulate every auth byte.
        foreach(byte b in auth)await client.WriteAsync(new[]{b});
        byte[] status=new byte[1];using var deadline=new CancellationTokenSource(5000);await client.ReadExactlyAsync(status,deadline.Token);
        if(status[0]!=0)return status;
        byte[] result=new byte[41];await client.ReadExactlyAsync(result.AsMemory(1),deadline.Token);return result;
    }
    public static async Task<int> Main(string[] args){
        try{
            string directory=Path.GetFullPath(args.FirstOrDefault()??"out/reports/wifi-tests");Directory.CreateDirectory(directory);
            var addresses=WifiIdentity.PrioritizeAddresses(new[]{
                new WifiIdentity.AddressCandidate("100.66.183.124",32,"Tailscale",false),
                new WifiIdentity.AddressCandidate("10.8.0.2",24,"WireGuard VPN",false),
                new WifiIdentity.AddressCandidate("192.168.137.1",24,"Microsoft Wi-Fi Direct Virtual Adapter",false),
                new WifiIdentity.AddressCandidate("192.168.1.20",24,"Wi-Fi",true),
                new WifiIdentity.AddressCandidate("169.254.1.2",16,"Unconfigured Ethernet",false),
                new WifiIdentity.AddressCandidate("127.0.0.1",8,"Loopback",false),
                new WifiIdentity.AddressCandidate("0.0.0.0",0,"Unspecified",false),
                new WifiIdentity.AddressCandidate("224.0.0.1",24,"Multicast",false)});
            Check(addresses[0]=="192.168.1.20","Prefer reachable LAN over a first-enumerated VPN address");
            Check(addresses[1]=="192.168.137.1","Keep hotspot addresses ahead of VPNs");
            Check(addresses.Length==4&&addresses.Contains("10.8.0.2"),"Keep explicit VPN choices while excluding non-unicast addresses");
            using var identity=WifiIdentity.Create();identity.Save(directory);
            using(var restored=WifiIdentity.LoadOrCreate(directory)){
                Check(restored.Id==identity.Id&&restored.Pin==identity.Pin&&restored.Key.SequenceEqual(identity.Key),"DPAPI identity must survive reload");
                Check(!Encoding.UTF8.GetString(File.ReadAllBytes(Path.Combine(directory,"wifi-identity.bin"))).Contains(Convert.ToHexString(identity.Key)),"Persisted credential must be protected");
            }
            var uri=new Uri(identity.PairingCode("127.0.0.1"));Check(uri.Scheme=="addidisplay"&&uri.Host=="pair","QR must contain the pairing URI");
            using(var generator=new QRCodeGenerator())using(var qr=generator.CreateQrCode(identity.PairingCode("127.0.0.1"),QRCodeGenerator.ECCLevel.M))using(var png=new PngByteQRCode(qr)){
                byte[] pixels=png.GetGraphic(6);File.WriteAllBytes(Path.Combine(directory,"pairing-qr.png"),pixels);
                Check(pixels.AsSpan(0,8).SequenceEqual(new byte[]{137,80,78,71,13,10,26,10}),"Windows pairing QR must encode as PNG");
            }
            var native=new TcpListener(IPAddress.Loopback,0);native.Start();int nativePort=((IPEndPoint)native.LocalEndpoint).Port;
            string token=new('a',32);var disconnected=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            await using(var server=new WifiServer(identity,nativePort,token,2,60,(state,name)=>{if(state=="disconnected")disconnected.TrySetResult();},IPAddress.Loopback,0,true,0)){
                using(var udp=new UdpClient()){
                    await udp.SendAsync(Encoding.ASCII.GetBytes(WifiServer.DiscoveryRequest),new IPEndPoint(IPAddress.Loopback,server.ListeningDiscoveryPort!.Value));
                    using var deadline=new CancellationTokenSource(3000);var response=await udp.ReceiveAsync(deadline.Token);using var metadata=JsonDocument.Parse(response.Buffer);
                    Check(metadata.RootElement.GetProperty("id").GetString()==identity.Id,"Discovery PC identity");
                    Check(metadata.RootElement.GetProperty("port").GetInt32()==server.ListeningPort,"Discovery reachable TLS port");
                    Check(!metadata.RootElement.TryGetProperty("key",out _)&&!metadata.RootElement.TryGetProperty("pin",out _),"Discovery must not contain pairing credentials");
                }
                var accepted=native.AcceptTcpClientAsync();
                foreach(var protocol in new[]{SslProtocols.Tls12,SslProtocols.Tls13}){
                    using var tls=await Client(identity,server.ListeningPort,null,protocol);
                    Check(tls.SslProtocol==protocol,"Required TLS version negotiation");
                    Check((await Authenticate(tls,RandomNumberGenerator.GetBytes(32)))[0]==2,"Authentication is required on each supported TLS version");
                }
                using(var wrong=await Client(identity,server.ListeningPort)){
                    Check((await Authenticate(wrong,RandomNumberGenerator.GetBytes(32)))[0]==2,"Wrong pairing key must be rejected");
                    Check(!accepted.IsCompleted,"Rejected clients must never reach the native encoder");
                }
                bool rejectedPin=false;try{using var wrong=await Client(identity,server.ListeningPort,new string('0',64));}catch(AuthenticationException){rejectedPin=true;}
                Check(rejectedPin,"Wrong PC certificate pin must fail TLS");
                using(var malformed=await Client(identity,server.ListeningPort)){
                    byte[] prefix=new byte[38];"ADW1"u8.CopyTo(prefix);identity.Key.CopyTo(prefix,4);prefix[36]=255;prefix[37]=255;
                    await malformed.WriteAsync(prefix);byte[] reply=new byte[1];using var limit=new CancellationTokenSource(3000);await malformed.ReadExactlyAsync(reply,limit.Token);
                    Check(reply[0]==2&&!accepted.IsCompleted,"Oversized authentication metadata must be rejected before native access");
                }
                using(var client=await Client(identity,server.ListeningPort)){
                    byte[] prelude=await Authenticate(client,identity.Key);
                    Check(prelude.Length==41&&Encoding.ASCII.GetString(prelude,1,32)==token,"Session token must travel inside authenticated TLS");
                    Check(BinaryPrimitives.ReadUInt32LittleEndian(prelude.AsSpan(33))==2&&BinaryPrimitives.ReadUInt32LittleEndian(prelude.AsSpan(37))==60,"PC target must reach the client");
                    using var encoder=await accepted.WaitAsync(TimeSpan.FromSeconds(3));var wire=encoder.GetStream();
                    using(var busy=await Client(identity,server.ListeningPort))Check((await Authenticate(busy,identity.Key))[0]==1,"A second authenticated device must not steal the stream");
                    byte[] payload=RandomNumberGenerator.GetBytes(1_000_003),received=new byte[payload.Length];
                    var writing=wire.WriteAsync(payload).AsTask();using var readLimit=new CancellationTokenSource(5000);await client.ReadExactlyAsync(received,readLimit.Token);await writing;
                    Check(SHA256.HashData(payload).SequenceEqual(SHA256.HashData(received)),"TLS relay must preserve large fragmented video payloads");
                    byte[] control=new byte[52];
                    "ADI1"u8.CopyTo(control);control[4]=1;control[6]=3;control[8]=12;
                    control[16]=45;control[24]=1;control[28]=1;control[40]=1;control[45]=1;
                    await client.WriteAsync(control.AsMemory(0,19));await client.WriteAsync(control.AsMemory(19));
                    byte[] back=new byte[control.Length];await wire.ReadExactlyAsync(back,readLimit.Token);
                    Check(control.SequenceEqual(back),"Fragmented touch frames must reach the native loopback stream");
                }
                await disconnected.Task.WaitAsync(TimeSpan.FromSeconds(3));
                var acceptedAgain=native.AcceptTcpClientAsync();
                using(var resumed=await Client(identity,server.ListeningPort)){
                    Check((await Authenticate(resumed,identity.Key)).Length==41,"Saved pairing must reconnect after disconnect");
                    using var encoder=await acceptedAgain.WaitAsync(TimeSpan.FromSeconds(3));
                }
                // A silent TLS peer must not hold up listener shutdown.
                using var stalled=new TcpClient();await stalled.ConnectAsync(IPAddress.Loopback,server.ListeningPort);
                var elapsed=Stopwatch.StartNew();await server.DisposeAsync();Check(elapsed.Elapsed<TimeSpan.FromSeconds(3),"Shutdown must cancel stalled TLS handshakes");
            }
            native.Stop();
            if(args.Length>1){
                string executable=Path.GetFullPath(args[1]);
                string backend=args.Length>2?args[2]:"auto";
                await NativeIntegration(identity,executable,backend,adaptive:false);
                await NativeIntegration(identity,executable,backend,adaptive:true);
                await NativeIntegration(identity,executable,backend,adaptive:true,pipeline:true);
            }
            var report=new {passed=true,checks,transport="TLS 1.2/1.3 on loopback",nativeIntegration=args.Length>1,note="Automated fake-peer and optional synthetic native encoder checks; no phone, LAN firewall change, or optical measurement."};
            File.WriteAllText(Path.Combine(directory,"result.json"),JsonSerializer.Serialize(report,new JsonSerializerOptions {WriteIndented=true}));
            Console.WriteLine($"PASS: {checks} Wi-Fi identity, authentication, discovery, bidirectional transport, exclusion, reconnect and shutdown checks");return 0;
        }catch(Exception error){Console.Error.WriteLine(error);return 1;}
    }
    private static double Statistic(string[] fields,string key){
        string? field=fields.FirstOrDefault(value=>value.StartsWith(key,StringComparison.Ordinal));
        return field!=null&&double.TryParse(field.AsSpan(key.Length),NumberStyles.Float,CultureInfo.InvariantCulture,out double value)
            ? value : double.NaN;
    }
    private static async Task NativeIntegration(WifiIdentity identity,string executable,string backend,bool adaptive,bool pipeline=false){
        string token=new('b',32);var ready=new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var selected=new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
        var quality=new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
        var recovered=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var jitterReduced=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var telemetry=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        double lastSample=0;
        var info=new ProcessStartInfo(executable){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        foreach(string argument in new[]{"--token",token,"--test-pattern","--port","0","--control","--encoder",backend,
                "--image-quality",adaptive?"80":"15","--max-bandwidth",adaptive?"9":"17","--software-touch"})info.ArgumentList.Add(argument);
        if(adaptive){info.ArgumentList.Add("--quality");info.ArgumentList.Add("auto");}
        info.ArgumentList.Add("--latency");info.ArgumentList.Add("adaptive");
        var acknowledged=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        using var host=new Process {StartInfo=info};
        host.OutputDataReceived+=(_,e)=>{
            if(e.Data?.StartsWith("Listening on loopback:")==true)ready.TrySetResult(int.Parse(e.Data.Split(':')[1].Split(';')[0]));
            const string prefix="Encoder: backend=";
            if(e.Data?.StartsWith(prefix)==true)selected.TrySetResult(e.Data[prefix.Length..]);
            if(e.Data=="Wi-Fi metrics: rendered_millifps=39000 bitrate_mbps=6")quality.TrySetResult("9 to 6 Mbps");
            if(e.Data=="Wi-Fi metrics: rendered_millifps=58000 bitrate_mbps=7")recovered.TrySetResult();
            if(e.Data=="Wi-Fi metrics: rendered_millifps=59000 bitrate_mbps=6")jitterReduced.TrySetResult();
            if(e.Data=="Wi-Fi quality: encoder could not change bitrate")quality.TrySetResult("fixed by driver");
            if(e.Data?.StartsWith("Presentation: ")==true && e.Data.Contains("latency=3 ") &&
                Statistic(e.Data.Split(' '),"render_roundtrip_us=")>0 &&
                (!pipeline || e.Data.Contains("window_us=1000000 "))) acknowledged.TrySetResult();
            if(e.Data?.StartsWith("frames=")==true){
                var fields=e.Data.Split(' ');
                double time=Statistic(fields,"sample_s=");
                double mbps=Statistic(fields,"recent_mbps=");
                if(double.IsFinite(time)&&time>lastSample&&double.IsFinite(mbps)&&mbps>0){
                    if(lastSample>0)telemetry.TrySetResult();
                    lastSample=time;
                }
            }
        };
        host.ErrorDataReceived+=(_,_)=>{};
        host.Start();host.BeginOutputReadLine();host.BeginErrorReadLine();
        try{
            int port=await ready.Task.WaitAsync(TimeSpan.FromSeconds(10));
            await using var server=new WifiServer(identity,port,token,4,60,(_,_)=>{},IPAddress.Loopback,0,false);
            using var client=await Client(identity,server.ListeningPort);await Authenticate(client,identity.Key);
            byte[] hello=new byte[88];"ADI1"u8.CopyTo(hello);hello[4]=1;hello[6]=1;hello[8]=48;hello[24]=1;hello[28]=1;Encoding.ASCII.GetBytes(token).CopyTo(hello,40);
            BinaryPrimitives.WriteUInt32LittleEndian(hello.AsSpan(32),pipeline?39u|128u|256u:adaptive?39u:1u);
            int reports=0;
            BinaryPrimitives.WriteUInt32LittleEndian(hello.AsSpan(72),2560);BinaryPrimitives.WriteUInt32LittleEndian(hello.AsSpan(76),1600);BinaryPrimitives.WriteUInt32LittleEndian(hello.AsSpan(80),4);BinaryPrimitives.WriteUInt32LittleEndian(hello.AsSpan(84),60);
            await client.WriteAsync(hello);using var limit=new CancellationTokenSource(20000);
            int video=0,keyframes=0,feedbackCount=0;long previousPts=-1;var flowing=Stopwatch.StartNew();
            ulong session=0;
            // The control socket can be silent throughout video playback. The
            // old five-second hello timeout must not terminate a healthy stream.
            while(video<3||flowing.Elapsed<TimeSpan.FromSeconds(adaptive?13:7)){
                byte[] header=new byte[40];await client.ReadExactlyAsync(header,limit.Token);
                if(!header.AsSpan(0,4).SequenceEqual("ADI1"u8))throw new Exception("Native stream header over TLS");
                int size=BinaryPrimitives.ReadInt32LittleEndian(header.AsSpan(8));if(size<0||size>16*1024*1024)throw new Exception("Unbounded native payload");
                byte[] payload=new byte[size];await client.ReadExactlyAsync(payload,limit.Token);
                int type=BinaryPrimitives.ReadUInt16LittleEndian(header.AsSpan(6));if(type==10)throw new Exception("Native encoder: "+Encoding.UTF8.GetString(payload));
                if(type==11)throw new Exception("Native stream stopped while the authenticated control socket was idle");
                if(type==6){
                    Check(BinaryPrimitives.ReadInt32LittleEndian(payload.AsSpan(4))==640&&BinaryPrimitives.ReadInt32LittleEndian(payload.AsSpan(8))==400,"Native negotiated dimensions over TLS");
                    int csd=BinaryPrimitives.ReadInt32LittleEndian(payload.AsSpan(16));
                    Check(csd>0&&csd==payload.Length-(adaptive?24:20),"Legacy Android must keep the original config layout");
                    if(adaptive)Check(BinaryPrimitives.ReadUInt32LittleEndian(payload.AsSpan(20+csd))==(pipeline?486u:102u),"Negotiate Adaptive, render acknowledgements and optional temporary pipeline without touch");
                    session=BinaryPrimitives.ReadUInt64LittleEndian(header.AsSpan(16));
                    if(pipeline){
                        byte[] started=new byte[40];
                        "ADI1"u8.CopyTo(started);started[4]=1;started[6]=2;started[24]=1;started[28]=1;
                        BinaryPrimitives.WriteUInt64LittleEndian(started.AsSpan(16),session);
                        await client.WriteAsync(started,limit.Token);
                    }
                }
                if(type==9){
                    Check(adaptive && size==28 && BinaryPrimitives.ReadUInt32LittleEndian(payload)>0 &&
                        BinaryPrimitives.ReadUInt32LittleEndian(payload.AsSpan(24)) is >=1 and <=4,"Host sample framing and encoder identity");
                    reports++;
                }
                if(type==7){
                    long pts=BinaryPrimitives.ReadInt64LittleEndian(header.AsSpan(32));
                    if(pts<=previousPts)throw new Exception("Video PTS must advance across missed slots");
                    // The test negotiated 60 FPS. Every timestamp must belong to
                    // the source presentation grid, including after a stall.
                    long slot=(pts*60+500000)/1000000;
                    if(pts!=slot*1000000/60)throw new Exception("Video PTS drifted off its frame grid");
                    previousPts=pts;
                    for(int i=0;i+5<payload.Length;i++){
                        if(payload[i]!=0||payload[i+1]!=0)continue;
                        int nal=payload[i+2]==1?i+3:payload[i+2]==0&&payload[i+3]==1?i+4:-1;
                        if(nal<0)continue;
                        int kind=(payload[nal]>>1)&63;
                        if(kind is >=16 and <=23){keyframes++;break;}
                    }
                    video++;
                }
                if(adaptive&&session!=0&&feedbackCount<11&&flowing.Elapsed>=TimeSpan.FromSeconds(feedbackCount+1)){
                    bool congested=feedbackCount<2;
                    bool jitter=feedbackCount>=8;
                    byte[] feedback=new byte[pipeline?144:84];
                    if(pipeline)BinaryPrimitives.WriteInt32LittleEndian(feedback.AsSpan(124),1000000);
                    "ADI1"u8.CopyTo(feedback);feedback[4]=1;feedback[6]=9;feedback[8]=(byte)(feedback.Length-40);feedback[28]=1;
                    feedback[68]=3;
                    BinaryPrimitives.WriteInt64LittleEndian(feedback.AsSpan(72),Math.Max(0,previousPts-40000));
                    BinaryPrimitives.WriteInt32LittleEndian(feedback.AsSpan(80),5000);
                    BinaryPrimitives.WriteUInt64LittleEndian(feedback.AsSpan(16),session);
                    BinaryPrimitives.WriteInt32LittleEndian(feedback.AsSpan(24),++feedbackCount);
                    BinaryPrimitives.WriteUInt32LittleEndian(feedback.AsSpan(40),congested?39000u:jitter?59000u:58000u);
                    BinaryPrimitives.WriteUInt32LittleEndian(feedback.AsSpan(44),congested?150u:jitter?67u:12u);
                    BinaryPrimitives.WriteUInt32LittleEndian(feedback.AsSpan(48),congested?180u:jitter?57u:20u);
                    await client.WriteAsync(feedback,limit.Token);
                }
            }
            string encoder=await selected.Task.WaitAsync(limit.Token);
            Check(adaptive ? reports>=2 : reports==0,"Only negotiated clients receive periodic host reports.");
            string actualBackend=encoder.Split(' ')[0];
            string requestedBackend=backend is "nvenc-p1" or "nvenc-p3" ? "nvenc" : backend;
            Check(backend=="auto"||actualBackend.Equals(requestedBackend,StringComparison.OrdinalIgnoreCase),"Requested hardware encoder must be used");
            if(backend is "nvenc-p1" or "nvenc-p3")
                Check(encoder.Split(' ').Contains($"preset={backend[6..].ToUpperInvariant()}"),"Requested NVENC preset must be used");
            Check(encoder.EndsWith(adaptive?"quality=auto bitrate_mbps=9":"quality=custom bitrate_mbps=11"),
                "Custom quality and bandwidth must determine the initial encoder target at the negotiated resolution");
            Check(telemetry.Task.IsCompletedSuccessfully,"Native video must emit timed bandwidth samples in increasing order");
            if(adaptive){
                Check(acknowledged.Task.IsCompletedSuccessfully,"Report an acknowledged frame round trip on the host.");
                string change=await quality.Task.WaitAsync(limit.Token);
                Check(actualBackend!="NVENC"||change=="9 to 6 Mbps","Authenticated feedback must adjust NVENC from 9 to 6 Mbps mid-stream");
                if(change=="9 to 6 Mbps"){
                    Check(recovered.Task.IsCompletedSuccessfully,"Stable render feedback must restore one Mbps without reconnecting");
                    Check(jitterReduced.Task.IsCompletedSuccessfully,"Recurring moderate stalls must reduce the target by one Mbps.");
                    change+=" to 7 to 6 Mbps";
                }
                Console.WriteLine($"{actualBackend} Wi-Fi Auto: {change}");
            }
            else Check(actualBackend=="NVENC"?keyframes==1:keyframes>=1,"Reliable streaming must start with an independent keyframe and avoid recurring NVENC IDRs");
            byte[] stop=new byte[40];"ADI1"u8.CopyTo(stop);stop[4]=1;stop[6]=11;await client.WriteAsync(stop);
            Check(video>=3&&flowing.Elapsed>=TimeSpan.FromSeconds(7),"Synthetic video must survive an idle control channel past the hello timeout");
            bool stopped=false;
            while(!stopped){
                byte[] header=new byte[40];await client.ReadExactlyAsync(header,limit.Token);
                int size=BinaryPrimitives.ReadInt32LittleEndian(header.AsSpan(8));Check(size>=0&&size<=16*1024*1024,"Bounded drain payload");
                byte[] payload=new byte[size];await client.ReadExactlyAsync(payload,limit.Token);
                stopped=BinaryPrimitives.ReadUInt16LittleEndian(header.AsSpan(6))==11;
            }
            Check(!host.HasExited,"Native stop control must end the session while keeping its listener alive");
        }finally{
            if(!host.HasExited){using var signal=EventWaitHandle.OpenExisting($"Local\\addiDisplayStop-{host.Id}");signal.Set();await host.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(12));}
        }
    }
}
