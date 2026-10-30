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

public record Tablet(string Serial,string State,string Model){public override string ToString()=>$"{Model}  ·  {Serial}";}
public record SavedSettings(string? Serial=null,string Resolution="native",int Fps=60);
public partial class MainWindow : Window {
    private readonly string root=AppContext.BaseDirectory;
    private readonly string[] arguments;
    private readonly string adb;
    private readonly string settingsPath=Path.Combine(SessionLog.DirectoryPath,"settings.json");
    private SavedSettings settings=new();
    private Process? host;
    private string? activeSerial;
    private bool busy,closing,refreshing;
    private int selectionVersion;
    public MainWindow(string[] args){
        arguments=args;InitializeComponent();adb=FindAdb();
        try{if(File.Exists(settingsPath))settings=JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(settingsPath))??new();}catch{ }
        FrameRate.ItemsSource=new[]{"60 fps","90 fps","120 fps"};FrameRate.SelectedIndex=Array.IndexOf(new[]{60,90,120},settings.Fps);if(FrameRate.SelectedIndex<0)FrameRate.SelectedIndex=0;
        Loaded+=async(_,_)=>{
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
    private void UpdateButtons(){StartButton.IsEnabled=!busy&&Devices.SelectedItem is Tablet {State:"device"}&&Resolution.SelectedItem!=null;StopButton.IsEnabled=!busy&&host is {HasExited:false};StartButton.Content=host is {HasExited:false}?"Apply & reconnect":"Start display";}
    private async void Refresh_Click(object sender,RoutedEventArgs e)=>await RefreshAsync();
    private async Task RefreshAsync(){
        if(busy)return;busy=true;UpdateButtons();
        try{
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
        }catch(Exception e){Status.Text=e.Message;SessionLog.Write("Device refresh: "+e.Message);}
        finally{busy=false;refreshing=false;UpdateButtons();}
    }
    private async void DeviceChanged(object sender,SelectionChangedEventArgs e){if(!refreshing)await LoadDeviceAsync();}
    private async Task LoadDeviceAsync(){
        int version=++selectionVersion;
        if(Devices.SelectedItem is not Tablet tablet)return;
        if(tablet.State!="device"){DeviceDetail.Text=tablet.State=="unauthorized"?"Unlock your tablet and allow USB debugging, then refresh.":"Tablet is offline. Reconnect USB, then refresh.";Resolution.ItemsSource=null;UpdateButtons();return;}
        try{
            var output=await Adb(tablet.Serial,"shell","wm","size");var match=Regex.Match(output,@"Physical size:\s*(\d+)x(\d+)");
            if(!match.Success)throw new Exception("Android did not report its physical display size.");
            int a=int.Parse(match.Groups[1].Value),b=int.Parse(match.Groups[2].Value);int w=Math.Max(a,b),h=Math.Min(a,b);
            if(version!=selectionVersion)return;
            Resolution.ItemsSource=ModeChoice.ForSize(w,h);Resolution.SelectedItem=Resolution.Items.Cast<ModeChoice>().FirstOrDefault(m=>m.Key==settings.Resolution)??Resolution.Items[0];
            DeviceDetail.Text=$"USB connected · {w} × {h} native · reported by Android";
            if(host==null)Status.Text="Ready. Select a resolution and frame rate, then start your display.";
        }catch(Exception e){if(version==selectionVersion){DeviceDetail.Text=e.Message;Resolution.ItemsSource=null;}}
        UpdateButtons();
    }
    private async void Start_Click(object sender,RoutedEventArgs e)=>await StartAsync();
    private async Task StartAsync(){
        if(busy||Devices.SelectedItem is not Tablet {State:"device"} tablet||Resolution.SelectedItem is not ModeChoice mode)return;
        busy=true;UpdateButtons();
        try{
            await StopCoreAsync();int fps=new[]{60,90,120}[Math.Max(0,FrameRate.SelectedIndex)];
            settings=new(tablet.Serial,mode.Key,fps);Directory.CreateDirectory(SessionLog.DirectoryPath);File.WriteAllText(settingsPath,JsonSerializer.Serialize(settings));
            string apk=Path.Combine(root,"addiDisplay.apk"),hostPath=Path.Combine(root,"addi-host.exe");
            if(!File.Exists(hostPath)||!File.Exists(apk))throw new Exception("Application files are missing. Extract the complete addiDisplay package.");
            Badge.Text="CONNECTING";Status.Text="Preparing the tablet…";
            var package=await Adb(tablet.Serial,"shell","dumpsys","package","dev.addidisplay");
            if(!package.Contains("versionName=0.2.0"))await Adb(tablet.Serial,"install","-r",apk);
            string token=Convert.ToHexString(RandomNumberGenerator.GetBytes(16)).ToLowerInvariant();
            var info=new ProcessStartInfo(hostPath){WorkingDirectory=root,UseShellExecute=false,CreateNoWindow=true,RedirectStandardOutput=true,RedirectStandardError=true};
            info.ArgumentList.Add("--token");info.ArgumentList.Add(token);
            var ready=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            var running=new Process {StartInfo=info,EnableRaisingEvents=true};
            running.OutputDataReceived+=(_,e)=>{if(e.Data==null)return;SessionLog.Write(e.Data);if(e.Data.StartsWith("Listening"))ready.TrySetResult();Dispatcher.BeginInvoke(()=>ProcessLine(e.Data,false,running));};
            running.ErrorDataReceived+=(_,e)=>{if(e.Data==null)return;SessionLog.Write(e.Data);Dispatcher.BeginInvoke(()=>ProcessLine(e.Data,true,running));};
            running.Exited+=(_,_)=>Dispatcher.BeginInvoke(()=>{if(host==running&&!busy){Badge.Text="STOPPED";Status.Text="Windows server stopped. Check the session log or start again.";UpdateButtons();}});
            if(!running.Start())throw new Exception("Could not start the Windows server");host=running;activeSerial=tablet.Serial;running.BeginOutputReadLine();running.BeginErrorReadLine();
            await ready.Task.WaitAsync(TimeSpan.FromSeconds(5));
            await Adb(tablet.Serial,"reverse","tcp:27183","tcp:27183");await Adb(tablet.Serial,"shell","input","keyevent","KEYCODE_WAKEUP");await Adb(tablet.Serial,"shell","am","force-stop","dev.addidisplay");
            await Adb(tablet.Serial,"shell","am","start","-W","-n","dev.addidisplay/.MainActivity","--es","token",token,"--es","resolution",mode.Key,"--ei","fps",fps.ToString());
            if(Badge.Text=="CONNECTING")Status.Text="Waiting for the tablet. Unlock its screen if needed...";SessionLog.Write($"Requested {mode.Key} {mode.Width}x{mode.Height} @ {fps}; tablet={tablet.Serial}");
        }catch(Exception e){try{await StopCoreAsync();}catch(Exception cleanup){SessionLog.Write("Cleanup: "+cleanup.Message);}Badge.Text="NEEDS ATTENTION";Status.Text=e.Message;SessionLog.Write("Start failed: "+e.Message);}
        finally{busy=false;UpdateButtons();}
    }
    private void ProcessLine(string line,bool error,Process owner){
        if(host!=owner)return;
        if(error){Badge.Text="NEEDS ATTENTION";Status.Text=line.Replace("Session: ","");return;}
        if(line.StartsWith("Connected: ")){Badge.Text="STREAMING";ActiveTarget.Text=line[11..].Replace(" HEVC","");Status.Text="Your tablet is an extended Windows display. Drag a window onto it.";}
        var fps=Regex.Match(line,@"avg_fps=([\d.]+)");if(fps.Success&&double.TryParse(fps.Groups[1].Value,CultureInfo.InvariantCulture,out double value))ActualFps.Text=$"{value:F1} fps";
        var capture=Regex.Match(line,@"captured_fps=([\d.]+)");if(capture.Success&&double.TryParse(capture.Groups[1].Value,CultureInfo.InvariantCulture,out double fresh))CapturedFps.Text=$"Capture: {fresh:F1} fps (before repeats)";
    }
    private async void Stop_Click(object sender,RoutedEventArgs e){if(busy)return;busy=true;UpdateButtons();try{await StopCoreAsync();Status.Text="Display stopped. You can reconnect whenever you're ready.";Badge.Text="READY";}catch(Exception error){Status.Text=error.Message;}finally{busy=false;UpdateButtons();}}
    private async Task StopCoreAsync(){
        var running=host;
        if(running!=null){
            if(!running.HasExited){using var signal=EventWaitHandle.OpenExisting($"Local\\addiDisplayStop-{running.Id}");signal.Set();await running.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(12));}
            host=null;running.Dispose();
        }
        if(activeSerial is string serial){activeSerial=null;try{await Adb(serial,"shell","am","force-stop","dev.addidisplay");await Adb(serial,"reverse","--remove","tcp:27183");}catch(Exception e){SessionLog.Write("USB cleanup: "+e.Message);}}
        ActualFps.Text="— fps";ActiveTarget.Text="Not connected";CapturedFps.Text="Capture: waiting";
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
            Badge.Text="READY";Status.Text="Display driver installed. You can start your tablet display.";
        }catch(Exception error){Status.Text=error.Message;SessionLog.Write("Driver setup: "+error.Message);}finally{busy=false;UpdateButtons();}
    }
    private void Logs_Click(object sender,RoutedEventArgs e){Directory.CreateDirectory(SessionLog.DirectoryPath);Process.Start(new ProcessStartInfo("explorer.exe",SessionLog.DirectoryPath){UseShellExecute=true});}
    private async void OnClosing(object? sender,CancelEventArgs e){
        if(closing)return;e.Cancel=true;if(busy){Status.Text="Please wait for the current operation to finish.";return;}
        busy=true;UpdateButtons();try{await StopCoreAsync();closing=true;Close();}catch(Exception error){SessionLog.Write("Closing: "+error.Message);Status.Text="Could not stop the server: "+error.Message;busy=false;UpdateButtons();}
    }
}
