using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using AddiDisplay.Server;

internal static class Program {
    [STAThread]
    private static int Main(string[] args){
        var app=new App();app.InitializeComponent();
        var window=new MainWindow(Array.Empty<string>());
        var output=Path.GetFullPath(args.FirstOrDefault()??"out/ui-review");Directory.CreateDirectory(output);
        T Named<T>(string name)=>(T)window.FindName(name);
        void Check(bool value,string message){if(!value)throw new Exception(message);}
        void Invoke(string name,params object[] values)=>typeof(MainWindow).GetMethod(name,BindingFlags.NonPublic|BindingFlags.Instance)!.Invoke(window,values);
        void Field(string name,object value)=>typeof(MainWindow).GetField(name,BindingFlags.NonPublic|BindingFlags.Instance)!.SetValue(window,value);
        Field("settingsPath",Path.Combine(output,"fixture-settings.json"));
        Field("settings",new SavedSettings());
        Named<ComboBox>("Quality").SelectedIndex=0;
        Check(System.Text.Json.JsonSerializer.Deserialize<SavedSettings>("{\"Fps\":120}")!.Quality=="balanced","Old saved settings must retain the previous quality");
        Check(!System.Text.Json.JsonSerializer.Deserialize<SavedSettings>("{\"Fps\":120}")!.AllowPublicWifi,"Legacy settings must keep Public firewall access opt-in");
        Check(QualityChoice.ForKey("unknown").Key=="balanced","Unknown saved quality must have a safe fallback");
        Check(QualityChoice.All[1].BitrateMbps(3200)==80&&QualityChoice.All[2].BitrateMbps(1600)==72,"UI quality hints must match host bitrate policy");
        void State(string state){var type=typeof(MainWindow).GetNestedType("ConnectionState",BindingFlags.NonPublic)!;Invoke("SetConnection",Enum.Parse(type,state));Invoke("UpdateButtons");}
        void Capture(string name,int width,int height,double scale=1){
            // No HWND or Loaded event: these checks never enumerate USB, install drivers, or start a stream.
            window.Width=width;window.Height=height;
            Invoke("LayoutNavigation",(double)width);
            var content=(FrameworkElement)window.Content;content.Measure(new Size(width,height));content.Arrange(new Rect(0,0,width,height));content.UpdateLayout();
            var bitmap=new RenderTargetBitmap((int)(width*scale),(int)(height*scale),96*scale,96*scale,PixelFormats.Pbgra32);bitmap.Render(content);
            var png=new PngBitmapEncoder();png.Frames.Add(BitmapFrame.Create(bitmap));using var file=File.Create(Path.Combine(output,name+".png"));png.Save(file);
        }
        State("Disconnected");
        Check(!Named<Button>("StartButton").IsEnabled,"Start must be disabled without a tablet");
        Check(Named<Button>("UsbRepairButton").IsEnabled,"USB package repair must be available even before discovery succeeds");
        Field("busy",true);Invoke("UpdateButtons");
        Check(!Named<Button>("UsbRepairButton").IsEnabled,"USB repair must not overlap another operation");
        Field("busy",false);Invoke("UpdateButtons");
        Capture("dashboard-empty",1060,830);
        // Use the discovery guard to select a fixture without triggering device IO.
        Field("refreshing",true);
        Named<ComboBox>("Devices").ItemsSource=new[]{new Tablet("test-tablet","device","Android tablet")};
        Named<ComboBox>("Devices").SelectedIndex=0;
        Named<ComboBox>("Transport").SelectedIndex=1;
        Named<ComboBox>("Resolution").ItemsSource=ModeChoice.ForSize(2560,1600);Named<ComboBox>("Resolution").SelectedIndex=0;
        Named<ComboBox>("FrameRate").SelectedIndex=0;
        Invoke("SyncDeviceCard");State("Ready");
        Named<TextBlock>("DeviceDetail").Text="USB connected · 2560 × 1600 native · reported by Android";
        Named<TextBlock>("Status").Text="Ready. Select a resolution and frame rate, then start streaming.";
        Check(Named<Button>("StartButton").IsEnabled,"Ready device must allow start");
        Check(Named<ComboBox>("Devices").Visibility==Visibility.Collapsed,"One device must not show a selector");
        var buttonForeground=(SolidColorBrush)Named<Button>("StartButton").Foreground;
        Check(buttonForeground.Color==Color.FromRgb(11,37,32),"Primary button must have dark text on mint");
        Check(((SolidColorBrush)window.Foreground).Color==Color.FromRgb(244,247,251),"Window text must inherit the readable palette");
        Capture("dashboard-ready",1060,830);
        using var owner=Process.GetCurrentProcess();Field("host",owner);
        State("Connecting");
        Check(!Named<Button>("StartButton").IsEnabled&&!Named<ComboBox>("Resolution").IsEnabled,"Connecting must block conflicting changes");
        Check(!Named<Button>("UsbRepairButton").IsEnabled,"USB repair must not interrupt a pending connection");
        Check(Named<Button>("StopButton").IsEnabled,"Connecting must remain cancellable");
        Invoke("ProcessLine","Connected: 2560x1600 @ 60 HEVC",false,owner);
        Check(Named<TextBlock>("Badge").Text=="Streaming","Host confirmation must set Streaming");
        Check(Named<Button>("StartButton").Visibility==Visibility.Collapsed,"Unchanged stream must hide Apply");
        Named<ComboBox>("FrameRate").SelectedIndex=2;Invoke("UpdateButtons");
        Check(Named<Button>("StartButton").Visibility==Visibility.Visible&&Named<Button>("StartButton").IsEnabled,"Changed FPS must enable Apply");
        Check(Named<TextBlock>("PendingChanges").Visibility==Visibility.Visible,"Pending restart must be explained");
        Invoke("ProcessLine","recent_fps=119.8 recent_capture_fps=42.1",false,owner);
        Check(Named<TextBlock>("ActualFps").Text.Contains("119"),"Sent metric must parse independently");
        Check(Named<TextBlock>("CapturedFps").Text.Contains("42"),"Unique metric must parse independently");
        Capture("dashboard-pending",1060,830);
        Named<ComboBox>("FrameRate").SelectedIndex=0;Invoke("UpdateButtons");
        Check(Named<Button>("StartButton").Visibility==Visibility.Collapsed,"Reverting settings must hide Apply");
        Named<ComboBox>("Quality").SelectedIndex=1;Invoke("UpdateButtons");
        Check(Named<Button>("StartButton").Visibility==Visibility.Visible&&Named<Button>("StartButton").IsEnabled,"Quality-only changes must enable Apply");
        Check(Named<TextBlock>("QualityHint").Text.Contains("80 Mbps"),"Native High must explain the requested bitrate");
        Named<ComboBox>("Quality").SelectedIndex=0;Invoke("UpdateButtons");
        Check(Named<Button>("StartButton").Visibility==Visibility.Collapsed,"Reverting quality must hide Apply");
        Invoke("ProcessLine","Encoder: async slots=4 preset=P1 quality=high bitrate_mbps=80",false,owner);
        Check(Named<TextBlock>("EncodingDetail").Text.Contains("High")&&Named<TextBlock>("EncodingDetail").Text.Contains("80 Mbps"),"Active quality must come from the encoder confirmation");
        foreach(var scale in new[]{1.0,1.25,1.5,2.0})Capture($"dashboard-scale-{scale:0.00}",1060,830,scale);
        Capture("dashboard-compact",640,600);Capture("dashboard-minimum",640,520);Capture("dashboard-wide",1600,900);
        foreach(var page in new[]{"Settings","Diagnostics","About"}){Named<RadioButton>(page+"Nav").IsChecked=true;Check(Named<StackPanel>(page+"Page").Visibility==Visibility.Visible,"Navigation must show "+page);Capture(page.ToLowerInvariant(),1060,830);Capture(page.ToLowerInvariant()+"-compact",640,600);}
        Invoke("ProcessLine","Session: fixture disconnect",true,owner);
        Check(Named<TextBlock>("Badge").Text=="Needs attention","Errors must not retain Streaming status");
        Check(Named<TextBlock>("ActualFps").Text=="—","Errors must clear stale metrics");
        Check(Named<Button>("RecoveryButton").Visibility==Visibility.Visible,"Errors must provide recovery");
        Field("host",null!);
        Named<ComboBox>("Devices").ItemsSource=new[]{new Tablet("a","unauthorized","Tablet A"),new Tablet("b","device","Tablet B")};Named<ComboBox>("Devices").SelectedIndex=0;
        State("Detected");Invoke("SyncDeviceCard");
        Check(Named<ComboBox>("Devices").Visibility==Visibility.Visible,"Multiple devices must allow switching");
        Check(!Named<Button>("StartButton").IsEnabled,"Unauthorized tablets must not start");
        Named<ComboBox>("Devices").SelectedIndex=1;Named<ComboBox>("Transport").SelectedIndex=0;
        Field("usbStateKnown",true);Field("usbEnabled",false);Invoke("SyncDeviceCard");
        Check(Named<TextBlock>("Badge").Text=="Device detected"&&!Named<Button>("StartButton").IsEnabled,"Direct USB needs its service before Ready");
        Field("usbEnabled",true);Invoke("SyncDeviceCard");
        Check(Named<Button>("StartButton").IsEnabled,"Direct USB may start once its service is available");
        Named<ComboBox>("Transport").SelectedIndex=2;Field("usbEnabled",false);
        Named<ComboBox>("Devices").ItemsSource=new[]{new Tablet("wifi","wifi","Wi-Fi tablet")};Named<ComboBox>("Devices").SelectedIndex=0;
        Named<ComboBox>("Resolution").ItemsSource=new[]{new ModeChoice("native","Native · auto size",1,0,0)};Named<ComboBox>("Resolution").SelectedIndex=0;
        Named<ComboBox>("Quality").SelectedItem=QualityChoice.ForKey("wireless");Invoke("SyncDeviceCard");State("Ready");
        Check(Named<Button>("StartButton").IsEnabled&&Named<Button>("StartButton").Content.ToString()=="Start Wi-Fi server","Wi-Fi can start without ADB or a USB driver");
        Check(Named<Border>("WifiCard").Visibility==Visibility.Visible,"Wi-Fi pairing controls belong to the Wi-Fi mode");
        Check(!Named<Button>("WifiPairButton").IsEnabled&&Named<StackPanel>("WifiPairingPanel").Visibility==Visibility.Collapsed,"Pairing secrets must stay hidden until a server is started and QR requested");
        Check(QualityChoice.ForKey("wireless").BitrateMbps(3200)==12&&QualityChoice.ForKey("wireless").BitrateMbps(1600)==8,"Wi-Fi bitrate must match the native host");
        Named<ComboBox>("Transport").SelectedIndex=1;Invoke("UpdateButtons");
        Check(Named<Border>("WifiCard").Visibility==Visibility.Collapsed,"Wi-Fi controls must hide in USB modes");
        Console.WriteLine("PASS: empty, ready, connecting, streaming, pending/reverted settings, independent FPS, error recovery, navigation, compact/wide layouts, 100/125/150/200% rendering.");
        return 0;
    }
}
