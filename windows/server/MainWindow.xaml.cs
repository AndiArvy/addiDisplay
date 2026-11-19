using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
namespace AddiDisplay.Server;

public record Tablet(string Serial,string State,string Model,string? UsbPath=null,bool Accessory=false){public override string ToString()=>Model;}
public record UsbTablet(string Path,string Name,bool Accessory);
public record SavedSettings(string? Serial=null,string Resolution="native",int Fps=60,string Transport="adb",string Quality="balanced",bool AllowPublicWifi=false);
public partial class MainWindow : Window {
    private readonly string root=AppContext.BaseDirectory;
    private readonly string[] arguments;
    private readonly string adb;
    private readonly string settingsPath=Path.Combine(SessionLog.DirectoryPath,"settings.json");
    private SavedSettings settings=new();
    private Process? host;
    private string? activeSerial;
    private bool busy,closing,refreshing,usbEnabled,usbStateKnown;
    private int selectionVersion;
    public MainWindow(string[] args){
        arguments=args;InitializeComponent();adb=FindAdb();
        DashboardNav.IsChecked=true;
        Width=Math.Min(Width,SystemParameters.WorkArea.Width);Height=Math.Min(Height,SystemParameters.WorkArea.Height);
        RestoreWindow();SourceInitialized+=(_,_)=>UseDarkTitleBar();
        try{if(File.Exists(settingsPath))settings=JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(settingsPath))??new();}catch{ }
        WifiPublicAccess.IsChecked=settings.AllowPublicWifi;
        string? option(string key){int i=Array.IndexOf(arguments,key);return i>=0&&i+1<arguments.Length?arguments[i+1]:null;}
        if(option("--transport") is string transport)settings=settings with {Transport=transport};
        settings=settings with {Quality=QualityChoice.ForKey(option("--quality")??settings.Quality).Key};
        Quality.ItemsSource=QualityChoice.All;Quality.SelectedItem=QualityChoice.ForKey(settings.Quality);
        Transport.ItemsSource=new[]{"USB accessory · direct","ADB · developer connection","Wi-Fi · local network"};Transport.SelectedIndex=settings.Transport=="usb"?0:settings.Transport=="wifi"?2:1;
        FrameRate.ItemsSource=new[]{"60 fps","90 fps","120 fps"};FrameRate.SelectedIndex=Array.IndexOf(new[]{60,90,120},settings.Fps);if(FrameRate.SelectedIndex<0)FrameRate.SelectedIndex=0;
        Loaded+=async(_,_)=>{
            await RefreshUsbStateAsync();
            await RefreshAsync();
            if(arguments.Contains("--auto-start")){
                string? value(string key){int i=Array.IndexOf(arguments,key);return i>=0&&i+1<arguments.Length?arguments[i+1]:null;}
                if(value("--serial") is string serial)Devices.SelectedItem=Devices.Items.Cast<Tablet>().FirstOrDefault(t=>t.Serial==serial);
                await LoadDeviceAsync();
                if(value("--resolution") is string res)Resolution.SelectedItem=Resolution.Items.Cast<ModeChoice>().FirstOrDefault(m=>m.Key==res);
                if(int.TryParse(value("--fps"),out int fps))FrameRate.SelectedIndex=Array.IndexOf(new[]{60,90,120},fps);
                await StartAsync();
            }
        };
        Closing+=OnClosing;
    }
    private static string FindAdb(){
        const string existing=@"C:\Program Files\obs-studio\data\obs-plugins\droidcam-obs\adb\adb.exe";
        foreach(var process in Process.GetProcessesByName("adb")){try{var path=process.MainModule?.FileName;if(path!=null&&File.Exists(path))return path;}catch{ }finally{process.Dispose();}}
        if(File.Exists(existing))return existing;
        var bundled=Path.Combine(AppContext.BaseDirectory,"adb","adb.exe");return File.Exists(bundled)?bundled:"adb.exe";
    }
    private static async Task<(int Code,string Output)> RunAsync(string file,IEnumerable<string> args,int timeout=30000){
        var info=new ProcessStartInfo(file){UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
        foreach(var arg in args)info.ArgumentList.Add(arg);
        using var process=Process.Start(info)??throw new Exception("Could not start "+Path.GetFileName(file));
        var stdout=process.StandardOutput.ReadToEndAsync();var stderr=process.StandardError.ReadToEndAsync();
        using var deadline=new CancellationTokenSource(timeout);
        try{await process.WaitForExitAsync(deadline.Token);}catch(OperationCanceledException){try{process.Kill();}catch{ }throw new Exception(Path.GetFileName(file)+" timed out. Check the USB connection.");}
        return(process.ExitCode,(await stdout)+"\n"+(await stderr));
    }
    private async Task<string> Adb(string serial,params string[] args){
        var result=await RunAsync(adb,new[]{"-s",serial}.Concat(args));
        bool launching=args.Length>=3&&args[0]=="shell"&&args[1]=="am"&&args[2]=="start";
        if(result.Code!=0||(launching&&result.Output.Contains("Error:")))
            throw new Exception(launching?"Could not launch the Android app. Reinstall the bundled APK and retry.":result.Output.Trim());
        return result.Output;
    }
    private async Task RefreshUsbStateAsync(){
        try{var result=await RunAsync("pnputil.exe",new[]{"/enum-drivers","/class","USBDevice"});if(result.Code!=0)throw new Exception(result.Output.Trim());usbEnabled=result.Output.Contains("AddiUsb.inf",StringComparison.OrdinalIgnoreCase);usbStateKnown=true;}
        catch(Exception error){usbStateKnown=false;DiagnosticDetail.Text=error.Message;SessionLog.Write("USB state: "+error.Message);}
        UpdateButtons();
    }
    private async void TransportChanged(object sender,SelectionChangedEventArgs e){if(IsLoaded&&!busy){if(IsWifi&&settings.Transport!="wifi"){Quality.SelectedItem=QualityChoice.ForKey("wireless");FrameRate.SelectedIndex=0;}settings=settings with {Transport=IsWifi?"wifi":Transport.SelectedIndex==0?"usb":"adb"};HidePairing();SaveSettings();await RefreshAsync();}}
    private async void Refresh_Click(object sender,RoutedEventArgs e)=>await RefreshAsync();
    private async Task RefreshAsync(){
        if(busy||IsHostRunning)return;busy=true;SetConnection(ConnectionState.Disconnected);UpdateButtons();
        refreshing=true;Devices.ItemsSource=null;Resolution.ItemsSource=null;
        try{
            WifiCard.Visibility=IsWifi?Visibility.Visible:Visibility.Collapsed;
            if(IsWifi){
                RefreshWifiAddresses();Devices.ItemsSource=new[]{new Tablet("wifi","wifi","Wi-Fi tablet")};Devices.SelectedIndex=0;
                refreshing=false;await LoadDeviceAsync();return;
            }
            if(Transport.SelectedIndex==0){
                var usbResult=await RunAsync(Path.Combine(root,"addi-host.exe"),new[]{"--usb-list"});
                if(usbResult.Code!=0)throw new Exception(usbResult.Output.Trim());
                var tablets=JsonSerializer.Deserialize<List<UsbTablet>>(usbResult.Output.Trim())??new();
                var usb=tablets.Select(t=>new Tablet(t.Path,"usb",t.Name,t.Path,t.Accessory)).ToList();
                refreshing=true;Devices.ItemsSource=usb;Devices.SelectedItem=usb.FirstOrDefault(t=>t.Serial==settings.Serial)??usb.FirstOrDefault();refreshing=false;
                if(usb.Count==0){DeviceDetail.Text="No supported USB interface found. Enable or repair the USB accessory service in Settings, with File transfer selected on Android.";Resolution.ItemsSource=null;Status.Text=DeviceDetail.Text;}
                else await LoadDeviceAsync();
                return;
            }
            var result=await RunAsync(adb,new[]{"devices","-l"});if(result.Code!=0)throw new Exception(result.Output.Trim());
            var list=new List<Tablet>();
            foreach(string line in result.Output.Split('\n')){
                var m=Regex.Match(line,@"^(\S+)\s+(device|unauthorized|offline)\b(.*)$");if(!m.Success)continue;
                string model=Regex.Match(m.Groups[3].Value,@"model:(\S+)").Groups[1].Value.Replace('_',' ');
                list.Add(new(m.Groups[1].Value,m.Groups[2].Value,string.IsNullOrEmpty(model)?"Android tablet":model));
            }
            refreshing=true;Devices.ItemsSource=list;Devices.SelectedItem=list.FirstOrDefault(t=>t.Serial==settings.Serial)??list.FirstOrDefault();refreshing=false;
            if(list.Count==0){DeviceDetail.Text="No tablet found. Connect USB and enable USB debugging on Android.";Resolution.ItemsSource=null;}
            await LoadDeviceAsync();
        }catch(Exception e){SetConnection(ConnectionState.Error);Status.Text="Could not refresh devices. Check the connection and open diagnostics for details.";DiagnosticDetail.Text=e.Message;SessionLog.Write("Device refresh: "+e.Message);}
        finally{busy=false;refreshing=false;SyncDeviceCard();UpdateButtons();}
    }
    private async void DeviceChanged(object sender,SelectionChangedEventArgs e){if(!refreshing){await LoadDeviceAsync();SyncDeviceCard();}}
    private async Task LoadDeviceAsync(){
        int version=++selectionVersion;
        Resolution.ItemsSource=null;UpdateButtons();
        if(Devices.SelectedItem is not Tablet tablet){Resolution.ItemsSource=null;SyncDeviceCard();return;}
        if(tablet.UsbPath!=null||tablet.State=="wifi"){
            Resolution.ItemsSource=new[]{new ModeChoice("native","Native · auto size",1,0,0),new ModeChoice("half","Half · auto size",2,0,0),new ModeChoice("quarter","Quarter · auto size",4,0,0)};
            Resolution.SelectedItem=Resolution.Items.Cast<ModeChoice>().FirstOrDefault(m=>m.Key==settings.Resolution)??Resolution.Items[0];
            DeviceDetail.Text=tablet.State=="wifi"?"Native size is reported by Android when the paired tablet connects.":tablet.Accessory?"USB accessory connected · approve the tablet's USB prompt if requested.":"Direct USB startup interface ready · the tablet switches to accessory mode when started.";
            Status.Text=tablet.State=="wifi"?"Start the Wi-Fi server, then scan its pairing QR using addiDisplay on Android.":"Install the bundled Android APK once, then start the display and allow its USB accessory prompt.";UpdateButtons();return;
        }
        if(tablet.State!="device"){DeviceDetail.Text=tablet.State=="unauthorized"?"Unlock your tablet and allow USB debugging, then refresh.":"Tablet is offline. Reconnect USB, then refresh.";Resolution.ItemsSource=null;UpdateButtons();return;}
        try{
            var output=await Adb(tablet.Serial,"shell","wm","size");var match=Regex.Match(output,@"Physical size:\s*(\d+)x(\d+)");
            if(!match.Success)throw new Exception("Android did not report its physical display size.");
            int a=int.Parse(match.Groups[1].Value),b=int.Parse(match.Groups[2].Value);int w=Math.Max(a,b),h=Math.Min(a,b);
            if(version!=selectionVersion)return;
            Resolution.ItemsSource=ModeChoice.ForSize(w,h);Resolution.SelectedItem=Resolution.Items.Cast<ModeChoice>().FirstOrDefault(m=>m.Key==settings.Resolution)??Resolution.Items[0];
            DeviceDetail.Text=$"USB connected · {w} × {h} native · reported by Android";
            if(host==null)Status.Text="Ready. Select a resolution and frame rate, then start your display.";
        }catch(Exception e){if(version==selectionVersion){DeviceDetail.Text="Could not read the tablet display. Check its USB permission, then refresh.";DiagnosticDetail.Text=e.Message;Resolution.ItemsSource=null;SetConnection(ConnectionState.Error);Status.Text=DeviceDetail.Text;}}
        UpdateButtons();
    }
    private async void Start_Click(object sender,RoutedEventArgs e)=>await StartAsync();
    private async Task StartAsync(){
        if(busy||(Transport.SelectedIndex==0&&!usbEnabled)||Devices.SelectedItem is not Tablet tablet||(tablet.State!="device"&&tablet.State!="usb"&&tablet.State!="wifi")||Resolution.SelectedItem is not ModeChoice mode)return;
        busy=true;SetConnection(IsHostRunning?ConnectionState.Reconnecting:ConnectionState.Connecting);UpdateButtons();
        try{
            await StopCoreAsync();int fps=new[]{60,90,120}[Math.Max(0,FrameRate.SelectedIndex)];
            settings=new(tablet.Serial,mode.Key,fps,IsWifi?"wifi":tablet.UsbPath!=null?"usb":"adb",SelectedQuality.Key,settings.AllowPublicWifi);Directory.CreateDirectory(SessionLog.DirectoryPath);File.WriteAllText(settingsPath,JsonSerializer.Serialize(settings));
            string apk=Path.Combine(root,"addiDisplay.apk"),hostPath=Path.Combine(root,"addi-host.exe");
            if(!File.Exists(hostPath)||!File.Exists(apk))throw new Exception("Application files are missing. Extract the complete addiDisplay package.");
            Status.Text=IsWifi?"Starting the encrypted Wi-Fi server…":"Preparing the tablet…";
            if(tablet.UsbPath==null&&!IsWifi){
                var package=await Adb(tablet.Serial,"shell","dumpsys","package","dev.addidisplay");
                if(!package.Contains("versionName=0.7.0"))await Adb(tablet.Serial,"install","-r",apk);
            }
            string token=Convert.ToHexString(RandomNumberGenerator.GetBytes(16)).ToLowerInvariant();
            var info=new ProcessStartInfo(hostPath){WorkingDirectory=root,UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
            info.ArgumentList.Add("--token");info.ArgumentList.Add(token);
            info.ArgumentList.Add("--quality");info.ArgumentList.Add(settings.Quality);
            if(tablet.UsbPath!=null){foreach(string argument in new[]{"--usb","--usb-path",tablet.UsbPath,"--resolution",mode.Key,"--fps",fps.ToString()})info.ArgumentList.Add(argument);}
            if(IsWifi){info.ArgumentList.Add("--port");info.ArgumentList.Add("0");info.ArgumentList.Add("--control");}
            var ready=new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
            var running=new Process {StartInfo=info,EnableRaisingEvents=true};
            running.OutputDataReceived+=(_,e)=>{if(e.Data==null)return;SessionLog.Write(e.Data);if(e.Data.StartsWith("Listening")){var port=Regex.Match(e.Data,@"loopback:(\d+)");ready.TrySetResult(port.Success?int.Parse(port.Groups[1].Value):0);}Dispatcher.BeginInvoke(()=>ProcessLine(e.Data,false,running));};
            running.ErrorDataReceived+=(_,e)=>{if(e.Data==null)return;SessionLog.Write(e.Data);Dispatcher.BeginInvoke(()=>ProcessLine(e.Data,true,running));};
            running.Exited+=(_,_)=>Dispatcher.BeginInvoke(()=>{if(host==running&&!busy){ResetMetrics();SetConnection(ConnectionState.Error);Status.Text="Streaming stopped unexpectedly. Check the connection, then try again.";UpdateButtons();}});
            if(!running.Start())throw new Exception("Could not start the Windows server");host=running;activeSerial=tablet.UsbPath==null&&!IsWifi?tablet.Serial:null;running.BeginOutputReadLine();running.BeginErrorReadLine();
            int localPort=await ready.Task.WaitAsync(TimeSpan.FromSeconds(5));
            if(IsWifi){
                wifiIdentity??=WifiIdentity.LoadOrCreate(SessionLog.DirectoryPath);
                wifi=new WifiServer(wifiIdentity,localPort,token,mode.Divisor,fps,WifiEvent);
                activeResolution=mode.Key;activeFps=fps;activeDevice=tablet.Serial;
                SetConnection(ConnectionState.Ready);WifiStatus.Text="Server running · waiting for the paired tablet";
                Status.Text="Wi-Fi server ready. Open addiDisplay on Android and scan the pairing QR, or reconnect to the saved PC.";
                SessionLog.Write("Wi-Fi server started (TLS, local-network discovery)");return;
            }
            if(tablet.UsbPath!=null){Status.Text="Waiting for the tablet's USB accessory permission. Allow addiDisplay on its screen.";SessionLog.Write($"Requested USB accessory {mode.Key} @ {fps}");return;}
            await Adb(tablet.Serial,"reverse","tcp:27183","tcp:27183");await Adb(tablet.Serial,"shell","input","keyevent","KEYCODE_WAKEUP");await Adb(tablet.Serial,"shell","am","force-stop","dev.addidisplay");
            await Adb(tablet.Serial,"shell","am","start","-W","-n","dev.addidisplay/.MainActivity","--es","token",token,"--es","resolution",mode.Key,"--ei","fps",fps.ToString());
            if(connectionState is ConnectionState.Connecting or ConnectionState.Reconnecting)Status.Text="Waiting for the tablet. Unlock its screen if needed...";SessionLog.Write($"Requested {mode.Key} {mode.Width}x{mode.Height} @ {fps}; tablet={tablet.Serial}");
        }catch(Exception e){try{await StopCoreAsync();}catch(Exception cleanup){SessionLog.Write("Cleanup: "+cleanup.Message);}SetConnection(ConnectionState.Error);Status.Text=IsWifi?"Could not start the Wi-Fi server. Open Diagnostics for details.":"Could not start streaming. Check the tablet permission prompt and USB connection.";DiagnosticDetail.Text=e.Message;SessionLog.Write("Start failed: "+e.Message);}
        finally{busy=false;UpdateButtons();}
    }
    private void ProcessLine(string line,bool error,Process owner){
        if(host!=owner)return;
        if(line.StartsWith("Encoder: ")){
            var encoding=Regex.Match(line,@"quality=(\w+) bitrate_mbps=(\d+)");
            if(encoding.Success)EncodingDetail.Text=$"Image quality: {QualityChoice.ForKey(encoding.Groups[1].Value).Label} · target {encoding.Groups[2].Value} Mbps";
        }
        if(error){ResetMetrics();SetConnection(IsWifi&&wifi!=null?ConnectionState.Ready:ConnectionState.Error);Status.Text=IsWifi?"Wi-Fi stream interrupted. Keep the Android app open to reconnect, or check the local network.":"The stream was interrupted. Check the USB cable and tablet, then try again.";DiagnosticDetail.Text=line.Replace("Session: ","");UpdateButtons();return;}
        if(line.StartsWith("Connected: ")){
            activeResolution=(Resolution.SelectedItem as ModeChoice)?.Key;activeFps=settings.Fps;activeDevice=(Devices.SelectedItem as Tablet)?.Serial;SetConnection(ConnectionState.Streaming);ActiveTarget.Text=line[11..].Replace(" HEVC","");Status.Text="Your tablet is an extended Windows display. Drag a window onto it.";
            var target=Regex.Match(line,@"Connected: (\d+)x(\d+) @ (\d+) HEVC");
            if(target.Success){
                var mode=Resolution.Items.Cast<ModeChoice>().FirstOrDefault(m=>m.Width==int.Parse(target.Groups[1].Value)&&m.Height==int.Parse(target.Groups[2].Value));
                if(mode!=null){activeResolution=mode.Key;Resolution.SelectedItem=mode;int rate=int.Parse(target.Groups[3].Value);FrameRate.SelectedIndex=Array.IndexOf(new[]{60,90,120},rate);activeFps=rate;settings=settings with {Resolution=mode.Key,Fps=rate};File.WriteAllText(settingsPath,JsonSerializer.Serialize(settings));}
            }
            TargetFps.Text=activeFps.ToString();UpdateButtons();
        }
        if(Transport.SelectedIndex==0||IsWifi){
            var dimensions=Regex.Match(line,@"Tablet: native_width=(\d+) native_height=(\d+)");
            if(dimensions.Success){var key=(Resolution.SelectedItem as ModeChoice)?.Key??settings.Resolution;Resolution.ItemsSource=ModeChoice.ForSize(int.Parse(dimensions.Groups[1].Value),int.Parse(dimensions.Groups[2].Value));Resolution.SelectedItem=Resolution.Items.Cast<ModeChoice>().First(m=>m.Key==key);DeviceDetail.Text=$"{(IsWifi?"Wi-Fi":"USB accessory")} · {dimensions.Groups[1].Value} × {dimensions.Groups[2].Value} native";}
        }
        var fps=Regex.Match(line,@"\brecent_fps=([\d.]+)");if(!fps.Success)fps=Regex.Match(line,@"\bavg_fps=([\d.]+)");
        if(fps.Success&&double.TryParse(fps.Groups[1].Value,CultureInfo.InvariantCulture,out double value))ActualFps.Text=$"{value:F1}";
        var capture=Regex.Match(line,@"\brecent_capture_fps=([\d.]+)");if(!capture.Success)capture=Regex.Match(line,@"\bcaptured_fps=([\d.]+)");
        if(capture.Success&&double.TryParse(capture.Groups[1].Value,CultureInfo.InvariantCulture,out double fresh))CapturedFps.Text=$"{fresh:F1}";
    }
    private async void Stop_Click(object sender,RoutedEventArgs e){if(busy)return;busy=true;Status.Text="Stopping the stream…";UpdateButtons();try{await StopCoreAsync();Status.Text="Display stopped. You can reconnect whenever you're ready.";SetConnection(ReadyState);}catch(Exception error){SetConnection(ConnectionState.Error);Status.Text="Could not stop streaming. Open diagnostics for details.";DiagnosticDetail.Text=error.Message;}finally{busy=false;UpdateButtons();}}
    private async Task StopCoreAsync(){
        HidePairing();if(wifi!=null){var server=wifi;wifi=null;await server.DisposeAsync();WifiStatus.Text="Wi-Fi server stopped";}
        var running=host;
        if(running!=null){
            if(!running.HasExited){using var signal=EventWaitHandle.OpenExisting($"Local\\addiDisplayStop-{running.Id}");signal.Set();await running.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(12));}
            host=null;running.Dispose();
        }
        if(activeSerial is string serial){activeSerial=null;try{await Adb(serial,"shell","am","force-stop","dev.addidisplay");await Adb(serial,"reverse","--remove","tcp:27183");}catch(Exception e){SessionLog.Write("USB cleanup: "+e.Message);}}
        ResetMetrics();
    }
    private async void InstallDriver_Click(object sender,RoutedEventArgs e){
        if(busy)return;busy=true;UpdateButtons();
        try{
            await StopCoreAsync();Status.Text="Installing the display driver. Approve the Windows administrator prompt.";
            string script=Path.Combine(root,"tools","install-display.ps1");
            var start=new ProcessStartInfo("powershell.exe"){UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden,
                Arguments=$"-NoProfile -ExecutionPolicy Bypass -File \"{script}\" -PackageDirectory \"{Path.Combine(root,"driver")}\" -ReportDirectory \"{SessionLog.DirectoryPath}\""};
            using var install=Process.Start(start)??throw new Exception("Installer did not start");await install.WaitForExitAsync();
            if(install.ExitCode!=0)throw new Exception("Driver installation failed. Open the session logs for details.");
            SetConnection(ReadyState);Status.Text="Display driver installed. You can start your tablet display.";
        }catch(Exception error){SetConnection(ConnectionState.Error);Status.Text="Driver setup did not finish. Open diagnostics for details.";DiagnosticDetail.Text=error.Message;SessionLog.Write("Driver setup: "+error.Message);}finally{busy=false;UpdateButtons();}
    }
    private async void UsbServer_Click(object sender,RoutedEventArgs e){
        if(!usbStateKnown){await RefreshUsbStateAsync();return;}
        await ChangeUsbServiceAsync(!usbEnabled);
    }
    private async void UsbRepair_Click(object sender,RoutedEventArgs e)=>await ChangeUsbServiceAsync(true);
    private async Task ChangeUsbServiceAsync(bool enable){
        if(busy)return;busy=true;UpdateButtons();
        bool failed=false;string outcome="";
        try{
            await StopCoreAsync();Status.Text=enable?"Enabling the accessory server replaces this tablet's file-transfer driver. Approve the administrator prompt.":"Disabling the accessory server and restoring file transfer. Approve the administrator prompt.";
            string script=enable?"install-usb.ps1":"uninstall-usb.ps1";
            string extra=enable?$" -PackageDirectory \"{Path.Combine(root,"usb-driver")}\"":"";
            var start=new ProcessStartInfo("powershell.exe"){UseShellExecute=true,Verb="runas",WindowStyle=ProcessWindowStyle.Hidden,
                Arguments=$"-NoProfile -ExecutionPolicy Bypass -File \"{Path.Combine(root,"tools",script)}\"{extra} -ReportDirectory \"{SessionLog.DirectoryPath}\""};
            using var install=Process.Start(start)??throw new Exception("USB installer did not start");await install.WaitForExitAsync();
            if(install.ExitCode!=0)throw new Exception("USB server change failed. Open session logs for details.");
            await RefreshUsbStateAsync();
            if(usbEnabled!=enable)throw new Exception("Windows has not completed the USB driver change. Reconnect the tablet and check the session logs before trying again.");
            if(enable)Transport.SelectedIndex=0;
            SetConnection(ReadyState);outcome=enable?"Accessory server enabled. Install the bundled APK once, reconnect with File transfer selected, then start the display.":"Accessory server disabled. Unplug and reconnect the tablet, then select File transfer on Android. The normal Windows file-transfer driver is restored.";
        }catch(Exception error){failed=true;DiagnosticDetail.Text=error.Message;outcome="The USB service could not be changed. Open diagnostics for details.";SessionLog.Write("USB server: "+error.Message);}
        finally{await RefreshUsbStateAsync();busy=false;UpdateButtons();await RefreshAsync();if(failed)SetConnection(ConnectionState.Error);Status.Text=outcome;UpdateButtons();SessionLog.Write("USB server: "+outcome);}
    }
    private void Logs_Click(object sender,RoutedEventArgs e){Directory.CreateDirectory(SessionLog.DirectoryPath);Process.Start(new ProcessStartInfo("explorer.exe",SessionLog.DirectoryPath){UseShellExecute=true});}
    private async void OnClosing(object? sender,CancelEventArgs e){
        if(closing)return;e.Cancel=true;if(busy){Status.Text="Please wait for the current operation to finish.";return;}
        busy=true;UpdateButtons();try{await StopCoreAsync();SaveWindow();wifiIdentity?.Dispose();wifiIdentity=null;closing=true;_=Dispatcher.BeginInvoke(Close);}catch(Exception error){SessionLog.Write("Closing: "+error.Message);Status.Text="Could not stop the server: "+error.Message;busy=false;UpdateButtons();}
    }
}
