using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Media.Imaging;
using QRCoder;

namespace AddiDisplay.Server;

public partial class MainWindow {
    private WifiIdentity? wifiIdentity;
    private WifiServer? wifi;
    private string? pairingCode;
    private string? wifiDeviceName;
    private void WifiPublicAccessChanged(object sender,RoutedEventArgs e){if(IsLoaded&&!busy){settings=settings with {AllowPublicWifi=WifiPublicAccess.IsChecked==true};SaveSettings();}}
    private void WifiAddresses_Click(object sender,RoutedEventArgs e){HidePairing();RefreshWifiAddresses();UpdateButtons();}
    private void WifiAddressChanged(object sender,System.Windows.Controls.SelectionChangedEventArgs e){if(IsLoaded){HidePairing();UpdateButtons();}}
    private void RefreshWifiAddresses(){
        var old=WifiAddress.SelectedItem as string;var addresses=WifiIdentity.Addresses();
        WifiAddress.ItemsSource=addresses;WifiAddress.SelectedItem=addresses.Contains(old)?old:addresses.FirstOrDefault();
        WifiHelp.Text=addresses.Length==0?"Connect this PC to the local network, then refresh addresses.":"Choose the address on the same network as your Android device.";
    }
    private void HidePairing(){pairingCode=null;WifiQr.Source=null;WifiPairingPanel.Visibility=Visibility.Collapsed;}
    private void WifiPair_Click(object sender,RoutedEventArgs e){
        try{
            if(wifi==null||wifiIdentity==null)throw new InvalidOperationException("Select or resume Wi-Fi in Dashboard first.");
            RefreshWifiAddresses();
            if(WifiAddress.SelectedItem is not string address)throw new InvalidOperationException("Select this PC's local network address first.");
            pairingCode=wifiIdentity.PairingCode(address,wifi.ListeningPort);
            using var generator=new QRCodeGenerator();using var data=generator.CreateQrCode(pairingCode,QRCodeGenerator.ECCLevel.M);
            using var png=new PngByteQRCode(data);using var stream=new MemoryStream(png.GetGraphic(6));
            var bitmap=new BitmapImage();bitmap.BeginInit();bitmap.CacheOption=BitmapCacheOption.OnLoad;bitmap.StreamSource=stream;bitmap.EndInit();bitmap.Freeze();
            WifiQr.Source=bitmap;WifiPairingPanel.Visibility=Visibility.Visible;
        }catch(Exception error){Status.Text=error.Message;}
    }
    private void WifiCopy_Click(object sender,RoutedEventArgs e){
        try{if(pairingCode!=null){Clipboard.SetText(pairingCode);ShowToast("Private pairing code copied.");Status.Text="Paste the code into Wi-Fi pairing on Android.";} }
        catch(Exception){Status.Text="The clipboard is busy. Scan the QR code instead.";}
    }
    private async void WifiReset_Click(object sender, RoutedEventArgs e)
    {
        if (busy || !pairingCredentialsSaved || !ConfirmSetup("Reset Wi-Fi pairing",
            "This stops any active Wi-Fi stream and revokes all existing pairing codes. Each Android device will need to scan a new QR code.",
            "Reset pairing", danger: true)) return;
        busy = true;
        setupOperation = "Resetting Wi-Fi pairing…";
        SettingsFeedback.Visibility = Visibility.Collapsed;
        UpdateButtons();
        bool reset = false;
        try
        {
            if (IsWifi)
            {
                await StopCoreAsync();
                SetConnection(paused ? ConnectionState.Paused : ConnectionState.Waiting);
            }
            var replacement = await Task.Run(() =>
            {
                var identity = WifiIdentity.Create();
                try { identity.Save(SessionLog.DirectoryPath); return identity; }
                catch { identity.Dispose(); throw; }
            });
            wifiIdentity?.Dispose();
            wifiIdentity = replacement;
            ShowToast("Wi-Fi pairing reset. Scan the new QR on Android.");
            reset = true;
        }
        catch (Exception error)
        {
            SessionLog.Write("Wi-Fi pairing reset: " + error.Message);
            ShowSettingsError("Could not reset Wi-Fi pairing. Open session logs in Diagnostics for details.");
            ShowToast("Could not reset Wi-Fi pairing.", error: true);
        }
        finally
        {
            busy = false;
            setupOperation = null;
            UpdateButtons();
        }
        if (reset && IsWifi) await RunConnectionAsync();
    }
    private async void WifiFirewall_Click(object sender,RoutedEventArgs e){
        if(busy)return;busy=true;UpdateButtons();
        try{
            bool allowPublic=WifiPublicAccess.IsChecked==true;
            var start=new ProcessStartInfo("powershell.exe") {UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden,
                Arguments=$"-NoProfile -ExecutionPolicy Bypass -File \"{Path.Combine(root,"tools","install-wifi-firewall.ps1")}\" -ApplicationPath \"{Path.Combine(root,"addiDisplay.exe")}\"{(allowPublic?" -AllowPublicNetworks":"")}"};
            using var setup=Process.Start(start)??throw new Exception("Firewall setup did not start");await setup.WaitForExitAsync();
            if(setup.ExitCode!=0)throw new Exception("Firewall setup did not finish. Allow the Windows administrator prompt and retry.");
            Status.Text=allowPublic?"Wi-Fi allowed for this app's two ports on the local subnet, on Private and Public networks.":"Wi-Fi allowed on Private networks. If Windows labels your network Public, select Allow this app on Public networks and apply again.";
            ShowToast("Windows Firewall rules updated.");
        }catch(Exception error){Status.Text=error.Message;}
        finally{busy=false;UpdateButtons();}
    }
    private void ShowWifiWaiting(bool disconnected = false){
        wifiDeviceName=null;
        WifiStatus.Text="";
        SetConnection(disconnected ? ConnectionState.Disconnected : ConnectionState.Ready);
        Status.Text="Open addiDisplay on Android. Select Wi-Fi to reconnect, or pair a device for the first time.";
    }
    private void WifiEvent(Process owner,string state,string? name){
        Dispatcher.BeginInvoke(()=>{
            if(wifi==null||host!=owner||stoppingHost)return;
            if(state=="connected"){
                HidePairing();
                if (trial == null && wifiReportDevice != null && wifiReportDevice != name)
                    ResetProfileTools();
                wifiDeviceName=name;
                WifiStatus.Text="";
            }else if(state=="disconnected"){
                bool wasStreaming = connectionState is ConnectionState.Streaming or ConnectionState.Error;
                firstFrameDeadline = 0;
                receiverBuild = 0;
                layoutDialog?.Close();
                ResetMetrics();ShowWifiWaiting(wasStreaming);
            }else if(state=="discovery-unavailable")WifiStatus.Text="Server running · discovery unavailable; use the pairing QR or saved PC address";
            else {WifiStatus.Text="Connection interrupted · waiting for a reconnect";}
            UpdateButtons();
        });
    }
}
