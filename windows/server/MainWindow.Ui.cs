using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;

namespace AddiDisplay.Server;

public partial class MainWindow {
    private enum ConnectionState { Disconnected, Detected, Ready, Connecting, Streaming, Reconnecting, Error }
    private ConnectionState connectionState;
    private string? activeResolution,activeDevice;
    private int activeFps;
    private bool IsHostRunning=>host is {HasExited:false};
    private bool IsTransition=>connectionState is ConnectionState.Connecting or ConnectionState.Reconnecting;
    private ConnectionState ReadyState=>Devices.SelectedItem is Tablet {State:"device" or "usb" or "wifi"}
        ? (Resolution.SelectedItem==null||(Transport.SelectedIndex==0&&(!usbStateKnown||!usbEnabled))?ConnectionState.Detected:ConnectionState.Ready)
        : Devices.SelectedItem is Tablet?ConnectionState.Detected:ConnectionState.Disconnected;
    private bool HasChanges=>Resolution.SelectedItem is ModeChoice mode&&
        (mode.Key!=activeResolution||SelectedFps!=activeFps||SelectedQuality.Key!=settings.Quality||(Devices.SelectedItem as Tablet)?.Serial!=activeDevice);
    private int SelectedFps=>new[]{60,90,120}[Math.Clamp(FrameRate.SelectedIndex,0,2)];
    private QualityChoice SelectedQuality=>Quality.SelectedItem as QualityChoice??QualityChoice.All[0];

    private void SetConnection(ConnectionState state){
        connectionState=state;
        Badge.Text=state switch {
            ConnectionState.Detected=>"Device detected",ConnectionState.Ready=>"Ready",
            ConnectionState.Connecting=>"Connecting",ConnectionState.Streaming=>"Streaming",
            ConnectionState.Reconnecting=>"Reconnecting",ConnectionState.Error=>"Needs attention",_=>"Disconnected"
        };
        string brush=state switch {
            ConnectionState.Streaming or ConnectionState.Ready=>"Accent",
            ConnectionState.Connecting or ConnectionState.Reconnecting or ConnectionState.Detected=>"Warning",
            ConnectionState.Error=>"Error",_=>"Muted"
        };
        StatusDot.Fill=(Brush)FindResource(brush);Badge.Foreground=(Brush)FindResource(brush);
        DiagnosticState.Text=Badge.Text;
        if(state==ConnectionState.Streaming)DiagnosticDetail.Text="The host confirmed an active display session. Open session logs for detailed transport events.";
        RecoveryButton.Visibility=state==ConnectionState.Error?Visibility.Visible:Visibility.Collapsed;
        OperationProgress.Visibility=busy||IsTransition?Visibility.Visible:Visibility.Collapsed;
    }
    private void UpdateButtons(){
        // SelectionChanged can fire while InitializeComponent is still constructing the tree.
        if(StartButton==null||Transport==null||UsbServerToggle==null||UsbRepairButton==null||WifiResetButton==null)return;
        if(!busy&&IsTransition&&host is {HasExited:true}){
            ResetMetrics();SetConnection(ConnectionState.Error);Status.Text="The connection stopped. Check your USB cable and try again.";
        }
        bool running=IsHostRunning;
        bool usable=Devices.SelectedItem is Tablet {State:"device" or "usb" or "wifi"}&&Resolution.SelectedItem!=null;
        bool changed=running&&HasChanges;
        StartButton.Visibility=running&&!changed&&connectionState!=ConnectionState.Error?Visibility.Collapsed:Visibility.Visible;
        StartButton.IsEnabled=!busy&&!IsTransition&&usable&&(Transport.SelectedIndex!=0||(usbStateKnown&&usbEnabled));
        StartButton.Content=IsTransition?"Connecting…":busy?"Please wait…":running?connectionState==ConnectionState.Error?"Reconnect":"Apply changes":IsWifi?"Start Wi-Fi server":"Start streaming";
        StopButton.Visibility=running?Visibility.Visible:Visibility.Collapsed;
        StopButton.IsEnabled=!busy&&running;
        PendingChanges.Visibility=changed&&!IsTransition?Visibility.Visible:Visibility.Collapsed;
        Transport.IsEnabled=!busy&&!running;
        Devices.IsEnabled=!busy&&!running;
        Resolution.IsEnabled=!busy&&!IsTransition&&usable;
        FrameRate.IsEnabled=!busy&&!IsTransition&&usable;
        Quality.IsEnabled=!busy&&!IsTransition;
        UpdateQualityHint();
        RefreshButton.IsEnabled=!busy&&!running;
        UsbServerToggle.IsEnabled=!busy&&!IsTransition;
        UsbRepairButton.IsEnabled=!busy&&!IsTransition;
        WifiPairButton.IsEnabled=!busy&&wifi!=null;
        WifiAddress.IsEnabled=!busy;WifiResetButton.IsEnabled=!busy&&!IsTransition;WifiFirewallButton.IsEnabled=!busy;
        WifiCard.Visibility=IsWifi?Visibility.Visible:Visibility.Collapsed;
        InstallDriverButton.IsEnabled=!busy&&!IsTransition;
        UsbServerToggle.Content=!usbStateKnown?"Check USB accessory service":usbEnabled?"Disable USB accessory service":"Enable USB accessory service";
        UsbServiceStatus.Text=!usbStateKnown?"Service status unavailable · check again or open Diagnostics":usbEnabled?"Enabled · if your device is missing, repair the service":"Disabled · enable to use direct USB";
        OperationProgress.Visibility=busy||IsTransition?Visibility.Visible:Visibility.Collapsed;
        OperationProgress.IsIndeterminate=SystemParameters.ClientAreaAnimation;
        OperationProgress.Value=50;
    }
    private void SyncDeviceCard(){
        var tablet=Devices.SelectedItem as Tablet;
        DeviceName.Text=tablet?.Model??"Connect your tablet";
        Devices.Visibility=Devices.Items.Count>1?Visibility.Visible:Visibility.Collapsed;
        ConnectionMethod.Text=IsWifi?"Wi-Fi · encrypted local connection":tablet==null?"Connect your Android tablet using USB":tablet.UsbPath!=null?"USB accessory · direct connection":"USB · ADB connection";
        DeviceIdentifier.Text=tablet==null?"No device selected":$"Identifier: {tablet.Serial}\nDevice state: {tablet.State}";
        if(!IsHostRunning&&connectionState!=ConnectionState.Error)SetConnection(ReadyState);
        if(tablet==null&&connectionState!=ConnectionState.Error){Status.Text=Transport.SelectedIndex==0?"Select File transfer on Android. If the device is missing, enable or repair the USB accessory service in Settings, then refresh.":"Connect your tablet using USB, allow USB debugging, then refresh.";}
        if(connectionState==ConnectionState.Detected)Status.Text=Transport.SelectedIndex==0&&(!usbStateKnown||!usbEnabled)?"Check the USB accessory service in Settings to connect this tablet.":DeviceDetail.Text;
        UpdateButtons();
    }
    private void ConfigurationChanged(object sender,SelectionChangedEventArgs e){
        if(!IsLoaded||busy)return;
        if(!IsHostRunning){
            settings=settings with {Serial=(Devices.SelectedItem as Tablet)?.Serial??settings.Serial,Resolution=(Resolution.SelectedItem as ModeChoice)?.Key??settings.Resolution,Fps=SelectedFps,Quality=SelectedQuality.Key};SaveSettings();
        }
        UpdateButtons();
    }
    private void SaveSettings(){
        try{Directory.CreateDirectory(SessionLog.DirectoryPath);File.WriteAllText(settingsPath,JsonSerializer.Serialize(settings));}
        catch(Exception error){SessionLog.Write("Settings: "+error.Message);}
    }
    private void UpdateQualityHint(){
        var choice=SelectedQuality;
        string bitrate=Resolution.SelectedItem is ModeChoice {Width:>0} mode?$"Target {choice.BitrateMbps(mode.Width)} Mbps. ":"Bitrate adapts to the selected resolution. ";
        QualityHint.Text=bitrate+(choice.Key=="wireless"?"Wi-Fi uses a lower bitrate for a steadier wireless connection. For more detail, try Balanced or High after testing your network.":"Higher quality keeps more detail during motion and uses more bandwidth. If smoothness suffers, lower quality or FPS.");
    }
    private void ResetMetrics(){ActualFps.Text="—";CapturedFps.Text="—";TargetFps.Text="—";ActiveTarget.Text="No active stream";EncodingDetail.Text="No active encoder";}
    private void Navigation_Checked(object sender,RoutedEventArgs e){
        if(DashboardPage==null)return;
        string page=(string)((RadioButton)sender).Tag;
        DashboardPage.Visibility=page=="Dashboard"?Visibility.Visible:Visibility.Collapsed;
        SettingsPage.Visibility=page=="Settings"?Visibility.Visible:Visibility.Collapsed;
        DiagnosticsPage.Visibility=page=="Diagnostics"?Visibility.Visible:Visibility.Collapsed;
        AboutPage.Visibility=page=="About"?Visibility.Visible:Visibility.Collapsed;
        PageTitle.Text=page=="About"?"About addiDisplay":page;
        PageDescription.Text=page switch {
            "Settings"=>"Connection preferences and Windows setup.",
            "Diagnostics"=>"Connection help and session details.",
            "About"=>"More room to create.",_=>"Your tablet. More room to work."
        };
        ContentScroll.ScrollToTop();
    }
    private void Diagnostics_Click(object sender,RoutedEventArgs e)=>DiagnosticsNav.IsChecked=true;
    private void DisplaySettings_Click(object sender,RoutedEventArgs e){
        try{Process.Start(new ProcessStartInfo("ms-settings:display"){UseShellExecute=true});}
        catch(Exception error){Status.Text="Open Settings > System > Display in Windows to arrange your screens.";SessionLog.Write(error.Message);}
    }
    private void Window_SizeChanged(object sender,SizeChangedEventArgs e){
        LayoutNavigation(ActualWidth);
    }
    private void LayoutNavigation(double width){
        if(BrandName==null)return;
        bool compact=width<900;
        SidebarColumn.Width=new GridLength(compact?64:184);
        foreach(var label in new[]{BrandName,DashboardLabel,SettingsLabel,DiagnosticsLabel,AboutLabel,VersionLabel})
            label.Visibility=compact?Visibility.Collapsed:Visibility.Visible;
    }
    private record WindowPreferences(double Left,double Top,double Width,double Height,bool Maximized);
    private string WindowPreferencesPath=>Path.Combine(SessionLog.DirectoryPath,"window.json");
    private void RestoreWindow(){
        try{
            if(!File.Exists(WindowPreferencesPath))return;
            var saved=JsonSerializer.Deserialize<WindowPreferences>(File.ReadAllText(WindowPreferencesPath));
            if(saved==null)return;
            var desktop=new Rect(SystemParameters.VirtualScreenLeft,SystemParameters.VirtualScreenTop,SystemParameters.VirtualScreenWidth,SystemParameters.VirtualScreenHeight);
            var bounds=new Rect(saved.Left,saved.Top,Math.Max(MinWidth,saved.Width),Math.Max(MinHeight,saved.Height));
            if(!desktop.Contains(bounds))return;
            WindowStartupLocation=WindowStartupLocation.Manual;Left=bounds.Left;Top=bounds.Top;Width=bounds.Width;Height=bounds.Height;
            if(saved.Maximized)WindowState=WindowState.Maximized;
        }catch(Exception error){SessionLog.Write("Window preferences: "+error.Message);}
    }
    private void SaveWindow(){
        try{var bounds=RestoreBounds;Directory.CreateDirectory(SessionLog.DirectoryPath);File.WriteAllText(WindowPreferencesPath,JsonSerializer.Serialize(new WindowPreferences(bounds.Left,bounds.Top,bounds.Width,bounds.Height,WindowState==WindowState.Maximized)));}
        catch(Exception error){SessionLog.Write("Window preferences: "+error.Message);}
    }
    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr handle,int attribute,ref int value,int size);
    private void UseDarkTitleBar(){
        try{int enabled=1;DwmSetWindowAttribute(new WindowInteropHelper(this).Handle,20,ref enabled,sizeof(int));}
        catch(DllNotFoundException){ /* Older Windows versions retain the system title bar. */ }
    }
}
