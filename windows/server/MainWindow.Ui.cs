using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Animation;
using Shape = System.Windows.Shapes.Shape;

namespace AddiDisplay.Server;

public partial class MainWindow {
    private enum ConnectionState { Waiting, Detected, Ready, Connecting, Streaming, Paused, Error }
    private ConnectionState connectionState;
    private string? activeResolution,activeDevice;
    private string? streamingSize;
    private int activeFps;
    private string? encoderBackend;
    private bool adaptiveEncoding;
    private bool lightTheme;
    private StreamQuality activeImageSettings = new();
    private bool IsHostRunning => host is { HasExited: false };
    private bool HasChanges => SelectedMode.Key != activeResolution || SelectedFps != activeFps ||
        SelectedQuality != activeImageSettings || SelectedDevice?.Serial != activeDevice;
    private int SelectedFps => FrameRates[Math.Clamp(FrameRate.SelectedIndex, 0, FrameRates.Length - 1)];
    private StreamQuality SelectedQuality => new((int)ImageQuality.Value, (int)MaxBandwidth.Value,
        IsWifi && AdaptiveQuality.IsChecked == true);

    private void SetConnection(ConnectionState state)
    {
        bool changed = connectionState != state;
        connectionState = state;
        Badge.Text = state switch
        {
            ConnectionState.Detected when IsUsb && usbStateKnown && !usbEnabled => "Setup needed",
            ConnectionState.Detected => "Device detected",
            ConnectionState.Ready => IsWifi ? "Listening" : "Ready",
            ConnectionState.Connecting => "Connecting",
            ConnectionState.Streaming => "Streaming",
            ConnectionState.Paused => "Paused",
            ConnectionState.Error => "Needs attention",
            _ => "Waiting for device"
        };
        string brush = state switch
        {
            ConnectionState.Streaming or ConnectionState.Ready => "Accent",
            ConnectionState.Connecting or ConnectionState.Detected => "Warning",
            ConnectionState.Error => "Error",
            _ => "Muted"
        };
        StatusDot.SetResourceReference(Shape.FillProperty, brush);
        Badge.SetResourceReference(TextBlock.ForegroundProperty, brush);
        if (changed) FadeIn(ConnectionStatus, 0.62, 150);
        UpdatePerformanceStatus();
        DiagnosticState.Text = Badge.Text;
        if (state == ConnectionState.Streaming)
            DiagnosticDetail.Text = "The host confirmed an active display session.";
        RecoveryButton.Visibility = state == ConnectionState.Error ? Visibility.Visible : Visibility.Collapsed;
    }

    private void UpdateButtons()
    {
        // SelectionChanged can fire while InitializeComponent is still constructing the tree.
        if (StartButton == null || Transport == null || WifiResetButton == null) return;
        bool running = IsHostRunning;
        bool changed = running && HasChanges;
        bool setupNeeded = IsUsb && usbStateKnown && !usbEnabled;
        bool connecting = connectionState == ConnectionState.Connecting;
        bool active = running || connecting || connectionState == ConnectionState.Streaming;
        StartButton.Visibility = (paused || !active || connectionState == ConnectionState.Error) && !setupNeeded
            ? Visibility.Visible : Visibility.Collapsed;
        StartButton.IsEnabled = !busy;
        StartButton.Content = connectionState == ConnectionState.Error ? "Retry connection" : "Connect";
        StopButton.Visibility = paused ? Visibility.Collapsed : Visibility.Visible;
        StopButton.IsEnabled = !busy;
        StopButton.Content = connecting ? "Cancel connection" : active ? "Disconnect" : "Pause auto-connect";
        ApplyButton.IsEnabled = !busy;
        PendingChanges.Visibility = changed ? Visibility.Visible : Visibility.Collapsed;
        Transport.IsEnabled = !busy;
        Devices.IsEnabled = !busy;
        Resolution.IsEnabled = !busy;
        FrameRate.IsEnabled = !busy;
        ImageQuality.IsEnabled = !busy;
        MaxBandwidth.IsEnabled = !busy;
        AdaptiveQuality.IsEnabled = !busy;
        AdaptiveQuality.Visibility = IsWifi ? Visibility.Visible : Visibility.Collapsed;
        UpdateQualityHint();
        UpdateDevicePresentation();
        RefreshButton.IsEnabled = !busy && !paused && !running;
        UsbSetupButton.Visibility = setupNeeded ? Visibility.Visible : Visibility.Collapsed;
        UsbSetupButton.IsEnabled = !busy;
        UsbServerToggle.IsEnabled = !busy;
        UsbRepairButton.IsEnabled = !busy;
        WifiPairButton.IsEnabled = !busy && wifi != null;
        WifiAddress.IsEnabled = !busy;
        WifiResetButton.IsEnabled = !busy;
        WifiFirewallButton.IsEnabled = !busy;
        WifiCard.Visibility = IsWifi ? Visibility.Visible : Visibility.Collapsed;
        AndroidFpsMetric.Visibility = IsWifi ? Visibility.Visible : Visibility.Collapsed;
        WiredCard.Visibility = IsWifi ? Visibility.Collapsed : Visibility.Visible;
        InstallDriverButton.IsEnabled = !busy;
        InstallTouchButton.IsEnabled = !busy;
        InstallTouchButton.Visibility = TouchMethod.SelectedIndex == 1 ? Visibility.Visible : Visibility.Collapsed;
        TouchMethod.IsEnabled = !busy;
        NativeTouch.IsEnabled = !busy;
        UsbServerToggle.Content = !usbStateKnown ? "Check USB accessory driver" : usbEnabled ? "Disable USB accessory" : "Enable USB accessory";
        UsbServiceStatus.Text = !usbStateKnown ? "Check whether the USB driver is installed." : usbEnabled ? "Enabled" : "One-time setup required.";
        OperationProgress.Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
        OperationProgress.IsIndeterminate = SystemParameters.ClientAreaAnimation;
        OperationProgress.Value = 50;
    }

    private void SyncDeviceCard()
    {
        var device = SelectedDevice;
        Devices.Visibility = Devices.Items.Count > 1 ? Visibility.Visible : Visibility.Collapsed;
        DeviceDetail.Text = IsUsb
            ? "Install addiDisplay on Android once. If Android asks for a USB mode, choose File transfer."
            : "ADB opens addiDisplay automatically after you allow USB debugging.";
        DeviceIdentifier.Text = device == null ? "No device selected" : $"Identifier: {device.Serial}\nDevice state: {device.State}";
        UpdateButtons();
    }

    private void UpdateDevicePresentation()
    {
        string? model = IsWifi ? wifiDeviceName : SelectedDevice?.Model;
        DeviceName.Text = string.IsNullOrWhiteSpace(model) ? "Android device" : model;

        var mode = SelectedMode;
        string method = Transport.SelectedItem as string ?? "USB accessory";
        string? dimensions = connectionState == ConnectionState.Streaming ? streamingSize : null;
        if (dimensions == null && !IsWifi && SelectedDevice != null && mode.Width > 0 && mode.Height > 0)
            dimensions = $"{mode.Width} × {mode.Height}";
        DeviceSummary.Text = dimensions == null ? method : $"{method} · {dimensions}";
    }

    private void ShowWiredStatus()
    {
        string message = SelectedDevice?.State switch
        {
            "unauthorized" => "Unlock your Android device and allow USB debugging.",
            "offline" => "ADB is waiting for your Android device to come online.",
            _ when Devices.Items.Count > 1 => "Choose an Android device.",
            _ when IsUsb => "Plug in your Android device. USB accessory connects automatically.",
            _ => "Plug in your Android device with USB debugging enabled."
        };
        if (Status.Text != message) Status.Text = message;
    }

    private void ConfigurationChanged(object sender, RoutedEventArgs e)
    {
        if (!IsLoaded || busy || refreshing) return;
        if (!IsHostRunning) { SaveProfile(); SaveSettings(); }
        UpdateButtons();
    }

    private void SaveSettings(){
        try{Directory.CreateDirectory(SessionLog.DirectoryPath);File.WriteAllText(settingsPath,JsonSerializer.Serialize(settings));}
        catch(Exception error){SessionLog.Write("Settings: "+error.Message);}
    }
    private void UpdateQualityHint()
    {
        var quality = SelectedQuality;
        QualityValue.Text = $"{quality.Percent}%";
        BandwidthValue.Text = $"{quality.MaxBandwidth} Mbps";

        int width = SelectedMode.Width;
        int lower = quality.TargetMbps(width);
        int upper = width > 0 ? lower : quality.TargetMbps(StreamQuality.WideFrameThreshold + 1);
        string target = lower == upper ? $"{lower} Mbps" : $"{lower}–{upper} Mbps, depending on resolution";
        QualityHint.Text = quality.Adaptive ? $"Wi-Fi adjusts bitrate up to {target}." : $"Encoder target {target}.";
    }
    private void ShowEncodingDetail(int bitrate)
    {
        string target = adaptiveEncoding ? $"Adaptive Wi-Fi · {bitrate} Mbps target" : $"{bitrate} Mbps target";
        EncodingDetail.Text = encoderBackend is null
            ? target
            : $"{encoderBackend} HEVC · {target}";
    }
    private void ResetMetrics(){
        ClearStreamMetrics();
        streamingSize=null;
        WifiQualityStatus.Text="";
        ActiveTarget.Text="No active stream";
        EncodingDetail.Text="No active encoder";
        encoderBackend=null;
        adaptiveEncoding=false;
    }
    private void Navigation_Checked(object sender, RoutedEventArgs e)
    {
        if (Status == null) return;
        string page = (string)((RadioButton)sender).Tag;
        var current = page switch { "Settings" => SettingsPage, "Diagnostics" => DiagnosticsPage, "About" => AboutPage, _ => DashboardPage };
        foreach (var panel in new[] { DashboardPage, SettingsPage, DiagnosticsPage, AboutPage })
            panel.Visibility = panel == current ? Visibility.Visible : Visibility.Collapsed;
        PageTitle.Text = page == "About" ? "About addiDisplay" : page;
        bool dashboard = current == DashboardPage;
        Status.Visibility = PageDescription.Visibility = dashboard ? Visibility.Collapsed : Visibility.Visible;
        PageDescription.Text = page switch
        {
            "Settings" => "Connection preferences and Windows setup.",
            "Diagnostics" => "Connection help and session details.",
            "About" => "Version, developer, and project support.", _ => ""
        };
        FadeIn(current, 0.82, 140);
        ContentScroll.ScrollToTop();
    }

    private void FadeIn(UIElement element, double initial, int milliseconds)
    {
        if (!IsLoaded || !SystemParameters.ClientAreaAnimation) return;
        element.BeginAnimation(OpacityProperty, new DoubleAnimation(initial, 1, TimeSpan.FromMilliseconds(milliseconds))
        {
            FillBehavior = FillBehavior.Stop
        });
    }

    private void ThemeButton_Click(object sender, RoutedEventArgs e) => SetTheme(!lightTheme, persist: true);

    private void SetTheme(bool light, bool persist = false)
    {
        lightTheme = light;
        string path = "/addiDisplay;component/Themes/" + (light ? "Light.xaml" : "Dark.xaml");
        var dictionaries = Resources.MergedDictionaries;
        if (dictionaries[0].Source.OriginalString != path)
            dictionaries[0] = new ResourceDictionary { Source = new Uri(path, UriKind.Relative) };
        ThemeLabel.Text = light ? "Dark mode" : "Light mode";
        string action = light ? "Switch to dark mode" : "Switch to light mode";
        ThemeButton.ToolTip = action;
        System.Windows.Automation.AutomationProperties.SetName(ThemeButton, action);
        ThemeIcon.Data = (Geometry)FindResource(light ? "MoonIcon" : "SunIcon");
        UpdateTitleBar();
        if (persist)
        {
            settings = settings with { Theme = light ? "light" : "dark" };
            SaveSettings();
        }
    }
    private void Diagnostics_Click(object sender,RoutedEventArgs e)=>DiagnosticsNav.IsChecked=true;
    private void OpenAboutLink_Click(object sender, RoutedEventArgs e)
    {
        string address = (string)((Button)sender).Tag;
        try { Process.Start(new ProcessStartInfo(address) { UseShellExecute = true }); }
        catch (Exception error)
        {
            Status.Text = $"Could not open a browser. Go to {address}.";
            SessionLog.Write("Opening GitHub link: " + error.Message);
        }
    }
    private void DisplaySettings_Click(object sender,RoutedEventArgs e){
        try{Process.Start(new ProcessStartInfo("ms-settings:display"){UseShellExecute=true});}
        catch(Exception error){Status.Text="Open Settings > System > Display in Windows to arrange your screens.";SessionLog.Write(error.Message);}
    }
    private void Window_SizeChanged(object sender,SizeChangedEventArgs e){
        LayoutNavigation(ActualWidth);
    }
    private void LayoutNavigation(double width)
    {
        if (DashboardColumns == null) return;
        bool compact = width < 850;
        SidebarColumn.Width = new GridLength(compact ? 64 : 186);
        DeviceCard.Padding = new Thickness(compact ? 18 : 22);
        foreach (var label in new[] { BrandName, DashboardLabel, SettingsLabel, DiagnosticsLabel, AboutLabel, ThemeLabel })
            label.Visibility = compact ? Visibility.Collapsed : Visibility.Visible;

        bool columns = width >= 960;
        PerformanceColumn.Width = columns ? new GridLength(1, GridUnitType.Star) : new GridLength(0);
        DashboardGap.Width = new GridLength(columns ? 16 : 0);
        Grid.SetColumn(PerformanceCard, columns ? 2 : 0);
        Grid.SetRow(PerformanceCard, columns ? 0 : 1);

        bool inlineActions = width >= 1040;
        DeviceActionColumn.Width = inlineActions ? GridLength.Auto : new GridLength(0);
        DeviceActionGap.Width = new GridLength(inlineActions ? 16 : 0);
        Grid.SetColumn(ConnectionActions, inlineActions ? 2 : 0);
        Grid.SetRow(ConnectionActions, inlineActions ? 0 : 1);
        ConnectionActions.Margin = new Thickness(0, inlineActions ? 0 : 10, 0, 0);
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
    private void UpdateTitleBar(){
        IntPtr handle = new WindowInteropHelper(this).Handle;
        if (handle == IntPtr.Zero) return;
        try{int enabled=lightTheme?0:1;DwmSetWindowAttribute(handle,20,ref enabled,sizeof(int));}
        catch(DllNotFoundException){ /* Older Windows versions retain the system title bar. */ }
    }
}
