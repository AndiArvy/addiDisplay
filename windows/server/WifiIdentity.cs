using System.IO;
using System.Net;
using System.Net.NetworkInformation;
using System.Net.Sockets;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;
using System.Text.Json;

namespace AddiDisplay.Server;

// A private application identity, separate from the display-driver certificate.
// Neither the certificate nor its key is added to Windows' trust stores.
public sealed class WifiIdentity : IDisposable {
    private sealed record Stored(string Id,string Key,string Certificate);
    public string Id {get;}
    public byte[] Key {get;}
    public X509Certificate2 Certificate {get;}
    public string Pin=>Convert.ToHexString(SHA256.HashData(Certificate.RawData)).ToLowerInvariant();
    private WifiIdentity(string id,byte[] key,X509Certificate2 certificate){Id=id;Key=key;Certificate=certificate;}
    public static WifiIdentity Create(){
        using var rsa=RSA.Create(2048);
        var request=new CertificateRequest("CN=addiDisplay Wi-Fi",rsa,HashAlgorithmName.SHA256,RSASignaturePadding.Pkcs1);
        request.CertificateExtensions.Add(new X509BasicConstraintsExtension(false,false,0,true));
        request.CertificateExtensions.Add(new X509KeyUsageExtension(X509KeyUsageFlags.DigitalSignature|X509KeyUsageFlags.KeyEncipherment,true));
        request.CertificateExtensions.Add(new X509EnhancedKeyUsageExtension(new OidCollection {new("1.3.6.1.5.5.7.3.1")},true));
        using var generated=request.CreateSelfSigned(DateTimeOffset.UtcNow.AddDays(-1),DateTimeOffset.UtcNow.AddYears(5));
        return new(Guid.NewGuid().ToString("N"),RandomNumberGenerator.GetBytes(32),new X509Certificate2(generated.Export(X509ContentType.Pfx),"",X509KeyStorageFlags.Exportable));
    }
    internal static string StoragePath(string directory) => Path.Combine(directory, "wifi-identity.bin");
    public static WifiIdentity LoadOrCreate(string directory){
        Directory.CreateDirectory(directory);string file=StoragePath(directory);
        if(!File.Exists(file)){var created=Create();created.Save(directory);return created;}
        byte[] plain=ProtectedData.Unprotect(File.ReadAllBytes(file),null,DataProtectionScope.CurrentUser);
        try{
            var saved=JsonSerializer.Deserialize<Stored>(plain)??throw new InvalidDataException("Missing Wi-Fi identity");
            if(saved.Id.Length!=32||saved.Key.Length!=64)throw new InvalidDataException("Invalid Wi-Fi identity. Reset pairing in Settings.");
            return new(saved.Id,Convert.FromHexString(saved.Key),new X509Certificate2(Convert.FromBase64String(saved.Certificate),"",X509KeyStorageFlags.Exportable));
        }finally{CryptographicOperations.ZeroMemory(plain);}
    }
    public void Save(string directory){
        Directory.CreateDirectory(directory);var plain=JsonSerializer.SerializeToUtf8Bytes(new Stored(Id,Convert.ToHexString(Key),Convert.ToBase64String(Certificate.Export(X509ContentType.Pfx))));
        try{var target=StoragePath(directory);File.WriteAllBytes(target+".tmp",ProtectedData.Protect(plain,null,DataProtectionScope.CurrentUser));File.Move(target+".tmp",target,true);}
        finally{CryptographicOperations.ZeroMemory(plain);}
    }
    public string PairingCode(string address,int port=WifiServer.Port){
        if(!IPAddress.TryParse(address,out var ip)||ip.AddressFamily!=AddressFamily.InterNetwork)throw new ArgumentException("Select an IPv4 address for pairing");
        return $"addidisplay://pair?v=1&host={ip}&port={port}&id={Id}&pin={Pin}&key={Convert.ToHexString(Key).ToLowerInvariant()}";
    }
    public void Dispose(){CryptographicOperations.ZeroMemory(Key);Certificate.Dispose();}
    public record AddressCandidate(string Address,int PrefixLength,string Adapter,bool HasGateway);
    public static string[] PrioritizeAddresses(IEnumerable<AddressCandidate> candidates)=>candidates
        .Where(c=>IPAddress.TryParse(c.Address,out var ip)&&ip.AddressFamily==AddressFamily.InterNetwork&&!IPAddress.IsLoopback(ip)&&!ip.Equals(IPAddress.Any)&&!ip.ToString().StartsWith("169.254.",StringComparison.Ordinal)&&ip.GetAddressBytes()[0]<224)
        .OrderBy(c=>{
            var octets=IPAddress.Parse(c.Address).GetAddressBytes();
            bool local=octets[0]==10||(octets[0]==172&&octets[1] is >=16 and <=31)||(octets[0]==192&&octets[1]==168);
            bool vpn=System.Text.RegularExpressions.Regex.IsMatch(c.Adapter,@"tailscale|wireguard|wintun|openvpn|zerotier|\bvpn\b|hyper-v",System.Text.RegularExpressions.RegexOptions.IgnoreCase);
            return vpn||c.PrefixLength==32?3:local?0:2;
        }).ThenByDescending(c=>c.HasGateway).Select(c=>c.Address).Distinct().ToArray();
    public static string[] Addresses()=>PrioritizeAddresses(NetworkInterface.GetAllNetworkInterfaces()
        .Where(n=>n.OperationalStatus==OperationalStatus.Up&&n.NetworkInterfaceType!=NetworkInterfaceType.Loopback&&n.NetworkInterfaceType!=NetworkInterfaceType.Tunnel)
        .SelectMany(n=>n.GetIPProperties().UnicastAddresses.Select(a=>new AddressCandidate(a.Address.ToString(),a.PrefixLength,n.Name+" "+n.Description,n.GetIPProperties().GatewayAddresses.Any(g=>!g.Address.Equals(IPAddress.Any))))));
}
