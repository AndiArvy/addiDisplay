using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media.Animation;
using Shape = System.Windows.Shapes.Shape;

namespace AddiDisplay.Server;

public partial class MainWindow {
    private enum ConnectionState { Waiting, Detected, Ready, Connecting, Streaming, Paused, Disconnected, Error }
    private ConnectionState connectionState;
    private string? activeResolution,activeDevice;
    private string? streamingSize;
    private int activeFps;
    private EncoderStatus? encoderStatus;
    private string activeEncoder = "auto";
    private string activeLatency = "balanced";
    private bool activeEco;
    private string SelectedLatency => LatencyMethod.SelectedValue as string ?? "balanced";
    private static readonly EncoderOption[] LatencyOptions =
        [new("balanced", "Balanced"), new("fast", "Ultra Low Latency"), new("smooth", "Smooth"), new("adaptive", "Adaptive")];
    private bool adaptiveEncoding;
    private string? usbLink;
    private StreamQuality activeImageSettings = StreamQuality.Automatic;
    private StreamQuality qualityBase = StreamQuality.Automatic;
    private string activePlacement = "right", activePreset = "Custom";
    private static readonly string[] Placements = ["right", "left", "above", "below"];
    private static readonly string[] Presets = ["Custom", "Office", "Balanced", "Gaming", "Creative", "Max", "Power Saving"];
    private int receiverMaxFps, receiverBuild, androidPreset;
    private string SelectedPlacement => Placements[Math.Max(0, Placement.SelectedIndex)];
    private bool IsHostRunning => host is { HasExited: false };
    private bool HasChanges => (QuickPreset.SelectedItem as string ?? "Custom") != activePreset ||
        SelectedMode.Key != activeResolution || SelectedFps != (automaticRate ? 0 : activeFps) ||
        SelectedQuality != activeImageSettings || SelectedDevice?.Serial != activeDevice || SelectedEncoder != activeEncoder ||
        SelectedLatency != activeLatency || SelectedPlacement != activePlacement || (EcoMode.IsChecked == true) != activeEco;
    private int SelectedFps => FrameRate.SelectedIndex < 0 ? 60 : availableRates[FrameRate.SelectedIndex];
    private string ConnectionMethodLabel => Transport.SelectedItem as string ?? "USB accessory";
    public static readonly DependencyProperty CompactSettingsProperty = DependencyProperty.Register(
        nameof(CompactSettings), typeof(bool), typeof(MainWindow));
    public bool CompactSettings
    {
        get => (bool)GetValue(CompactSettingsProperty);
        private set => SetValue(CompactSettingsProperty, value);
    }
    private StreamQuality SelectedQuality => qualityBase with
    {
        Mode = qualityBase.Mode == "legacy" && QualityMode.SelectedIndex == 5 ? "legacy" :
            StreamQuality.Modes[Math.Max(0, QualityMode.SelectedIndex)],
        MaxBandwidth = LimitBitrate.IsChecked == true ? (int)MaxBandwidth.Value : StreamQuality.MaxBandwidthLimit,
        Manual = (int)ManualTarget.Value,
        Adaptive = IsWifi && AdaptiveQuality.IsChecked == true
    };

    private sealed record EncoderOption(string Key, string Label);
    private sealed record EncoderStatus(string Backend, string? Preset)
    {
        public string Label => Backend == "NVENC"
            ? Preset is null ? "NVIDIA NVENC" : $"NVIDIA NVENC {Preset}"
            : $"{Backend} Media Foundation";
    }

    private static readonly EncoderOption[] EncoderOptions =
    [
        new("auto", "Auto"),
        new("nvenc-p1", "NVIDIA NVENC P1"),
        new("nvenc-p3", "NVIDIA NVENC P3"),
        new("intel", "Intel Media Foundation"),
        new("amd", "AMD Media Foundation")
    ];
    private const string EncoderFallbackPrefix = "Encoder fallback: ";
    private string SelectedEncoder => EncoderMethod.SelectedValue as string ?? "auto";
    private static EncoderOption GetEncoderOption(string? key) => EncoderOptions.FirstOrDefault(option => option.Key == key) ?? EncoderOptions[0];

    private static EncoderStatus? ReadEncoderStatus(string line)
    {
        var backend = Regex.Match(line, @"\bbackend=(NVENC|Intel|AMD)\b");
        if (!backend.Success) return null;
        var preset = Regex.Match(line, @"\bpreset=(P1|P3)\b");
        return new(backend.Groups[1].Value, preset.Success ? preset.Groups[1].Value : null);
    }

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
            ConnectionState.Disconnected => "Disconnected",
            ConnectionState.Error => "Connection failed",
            _ => "Waiting for device"
        };
        string brush = state switch
        {
            ConnectionState.Streaming => "Success",
            ConnectionState.Ready => "Accent",
            ConnectionState.Connecting or ConnectionState.Detected => "Warning",
            ConnectionState.Error => "Error",
            _ => "Muted"
        };
        StatusDot.SetResourceReference(Shape.FillProperty, brush);
        Badge.SetResourceReference(TextBlock.ForegroundProperty, brush);
        Status.SetResourceReference(TextBlock.ForegroundProperty, state == ConnectionState.Error ? "Error" : "Muted");
        if (changed) FadeIn(ConnectionStatus, 0.62, 150);
        if (state == ConnectionState.Streaming) streamStartedAt ??= DateTimeOffset.Now;
        else streamStartedAt = null;
        UpdatePerformanceStatus();
        UpdateConnectionHealth();
        UpdateGlobalStatus();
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
        bool showUpgrade = (IsUsb || IsWifi) && !setupNeeded && trial == null &&
            (connecting || connectionState is ConnectionState.Error or ConnectionState.Disconnected ||
             (IsWifi && connectionState == ConnectionState.Ready)) &&
            receiverBuild < BundledAndroidVersionCode && NeedsNewReceiver(Preferences());
        UpgradeHint.Visibility = showUpgrade ? Visibility.Visible : Visibility.Collapsed;
        CompatibilityButton.IsEnabled = !busy;
        StartButton.IsEnabled = !busy;
        StartButton.Content = connectionState == ConnectionState.Error ? "Retry connection" : "Connect";
        StopButton.Visibility = paused ? Visibility.Collapsed : Visibility.Visible;
        StopButton.IsEnabled = !busy;
        StopButton.Content = connecting ? "Cancel connection" : active ? "Disconnect" : "Pause auto-connect";
        StopButton.Tag = active && !connecting ? "Disconnect" : null;
        ApplyButton.IsEnabled = !busy;
        PendingChanges.Visibility = changed ? Visibility.Visible : Visibility.Collapsed;
        bool streaming = connectionState == ConnectionState.Streaming;
        Transport.IsEnabled = !busy && !streaming;
        Transport.ToolTip = streaming ? "Disconnect the current stream to change the connection method." : null;
        Devices.IsEnabled = !busy && !streaming;
        Resolution.IsEnabled = !busy;
        FrameRate.IsEnabled = !busy;
        QuickPreset.IsEnabled = QualityMode.IsEnabled = Placement.IsEnabled = !busy;
        ManualTarget.IsEnabled = CancelEdits.IsEnabled = !busy;
        LimitBitrate.IsEnabled = MaxBandwidth.IsEnabled = !busy;
        EncoderMethod.IsEnabled = !busy;
        LatencyMethod.IsEnabled = !busy;
        EcoMode.IsEnabled = !busy;
        AdaptiveQuality.IsEnabled = !busy;
        AdaptiveQuality.Visibility = IsWifi ? Visibility.Visible : Visibility.Collapsed;
        UpdateQualityHint();
        UpdateConnectionSteps();
        UpdateDevicePresentation();
        RefreshButton.IsEnabled = !busy && !paused && !running;
        UsbSetupButton.Visibility = setupNeeded ? Visibility.Visible : Visibility.Collapsed;
        UsbSetupButton.IsEnabled = !busy;
        WifiPairButton.IsEnabled = !busy && wifi != null;
        WifiAddress.IsEnabled = !busy;
        WifiFirewallButton.IsEnabled = !busy;
        WifiCard.Visibility = IsWifi ? Visibility.Visible : Visibility.Collapsed;
        WiredCard.Visibility = IsWifi ? Visibility.Collapsed : Visibility.Visible;
        UpdateProfileTools();
        UpdateSettingsControls();
        UpdateGuideControls();
        UpdateConnectionHealth();
        UpdateGlobalStatus();
        OperationProgress.Visibility = busy ? Visibility.Visible : Visibility.Collapsed;
        OperationProgress.IsIndeterminate = SystemParameters.ClientAreaAnimation;
        OperationProgress.Value = 50;
    }

    private sealed record SetupStep(int Number, string Title, string Detail);

    private void UpdateConnectionSteps()
    {
        if (SetupSteps.ItemsSource != null && Equals(SetupSteps.Tag, SelectedMethod)) return;
        SetupSteps.Tag = SelectedMethod;
        SetupApk.Visibility = IsUsb ? Visibility.Visible : Visibility.Collapsed;
        StepsTitle.Text = IsWifi ? "Wi-Fi setup · Experimental" : IsUsb ? "Connect with USB" : "Connect with ADB";
        SetupStep[] steps = SelectedMethod switch
        {
            "wifi" => [
                new(1, "Join the same network", "Connect both devices to a trusted local network."),
                new(2, "Pair your Android device", "Select Pair an Android device on this PC. In the Android app, choose Wi-Fi and scan the private QR code."),
                new(3, "Start the display", "Choose this PC on Android and connect.")
            ],
            "adb" => [
                new(1, "Developer connection", "For everyday use, choose USB accessory and leave debugging off."),
                new(2, "Authorize this PC", "Use ADB only with an authorized development device."),
                new(3, "Start the display", "Open the APK on Android to install it, then select Connect.")
            ],
            _ => [
                new(1, "Install the Android app", "Copy addiDisplay.apk to Android, open it and tap Install."),
                new(2, "Plug in a data cable", "Unlock Android and connect it to this PC. USB debugging can stay off."),
                new(3, "Allow the accessory", "If Android asks, open addiDisplay. Once connected, drag a window to your new screen.")
            ]
        };
        SetupSteps.ItemsSource = steps;
    }

    private void SyncDeviceCard()
    {
        var device = SelectedDevice;
        Devices.Visibility = Devices.Items.Count > 1 ? Visibility.Visible : Visibility.Collapsed;
        DeviceDetail.Text = IsUsb
            ? "Install addiDisplay on Android once. If Android asks for a USB mode, choose File transfer."
            : "ADB opens addiDisplay automatically after you allow USB debugging.";
        string interfaceName = IsUsb ? "Interface: Android Accessory Interface\n" : "";
        DeviceIdentifier.Text = device == null ? "No device selected" : $"{interfaceName}Identifier: {device.Serial}\nDevice state: {device.State}";
        UpdateButtons();
    }

    private void UpdateDevicePresentation()
    {
        string? model = IsWifi ? wifiDeviceName : SelectedDevice?.Model;
        DeviceName.Text = string.IsNullOrWhiteSpace(model) ||
            model.Equals("Android Accessory Interface", StringComparison.OrdinalIgnoreCase) ? "Android device" : model;

        var mode = SelectedMode;
        string? dimensions = connectionState == ConnectionState.Streaming ? streamingSize : null;
        if (dimensions == null && !IsWifi && SelectedDevice != null && mode.Width > 0 && mode.Height > 0)
            dimensions = $"{mode.Width} × {mode.Height}";
        DeviceSummary.Text = dimensions == null ? ConnectionMethodLabel : $"{ConnectionMethodLabel} · {dimensions}";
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
        if (sender == QualityMode || sender == ManualTarget)
        {
            qualityBase = qualityBase with { Mode = StreamQuality.Modes[Math.Max(0, QualityMode.SelectedIndex)] };
            if (qualityBase.Mode == "custom") AdvancedDisplay.IsExpanded = true;
        }
        if (sender != Placement) QuickPreset.SelectedIndex = 0;
        SaveOfflineEdits();
        UpdateButtons();
    }

    private bool SaveSettings()
    {
        try
        {
            Directory.CreateDirectory(SessionLog.DirectoryPath);
            if (settings.Schema == 0)
            {
                var backup = settingsPath + ".pre-0.8.0";
                if (File.Exists(settingsPath) && !File.Exists(backup)) File.Copy(settingsPath, backup);
                settings = settings with { Schema = 1 };
            }
            var temporary = settingsPath + ".tmp";
            File.WriteAllText(temporary, JsonSerializer.Serialize(settings));
            File.Move(temporary, settingsPath, overwrite: true);
            return true;
        }
        catch (Exception error)
        {
            SessionLog.Write("Settings: " + error.Message);
            return false;
        }
    }
    private void UpdateQualityHint()
    {
        var quality = SelectedQuality;
        bool custom = quality.Mode == "custom";
        bool limited = !custom && LimitBitrate.IsChecked == true;
        LimitBitrate.Visibility = custom ? Visibility.Collapsed : Visibility.Visible;
        BitrateControls.Visibility = custom || limited ? Visibility.Visible : Visibility.Collapsed;
        MaxBandwidth.Visibility = limited ? Visibility.Visible : Visibility.Collapsed;
        ManualTarget.Visibility = custom ? Visibility.Visible : Visibility.Collapsed;
        BandwidthValue.Text = custom ? $"Custom target · {quality.Manual} Mbps" : $"Bitrate limit · {quality.MaxBandwidth} Mbps";
        var mode = SelectedMode;
        string fallback = QuickPreset.SelectedItem switch
        {
            "Gaming" or "Max" when SelectedFps < 120 => " · fallback from 120 FPS",
            _ => ""
        };
        string purpose = QuickPreset.SelectedItem switch
        {
            "Gaming" => "Low latency",
            "Office" or "Power Saving" => "Eco mode",
            "Creative" => "High quality",
            "Max" => "Maximum quality",
            "Balanced" => "Everyday use",
            _ => "Manual settings"
        };
        string rateLabel = SelectedFps == 0 ? "Auto FPS" : $"{SelectedFps} FPS";
        PresetHint.Text = $"{purpose} · {mode.Label} · {rateLabel}{fallback}";
        if (quality.Mode == "auto" && !limited)
        {
            QualityHint.Text = quality.Adaptive
                ? "Matches resolution and frame rate, then adjusts to Wi-Fi conditions."
                : IsUsb ? "Starts from resolution and frame rate, then adjusts during motion using USB feedback."
                : "Automatically matches your resolution and frame rate.";
            return;
        }
        if ((mode.Width == 0 || SelectedFps == 0) && !custom && quality.Mode != "legacy")
        {
            QualityHint.Text = limited
                ? $"Target calculated on connection · limited to {quality.MaxBandwidth} Mbps."
                : "Bitrate depends on the connected display and frame rate.";
            return;
        }
        int lower = quality.TargetMbps(mode.Width, mode.Height, SelectedFps);
        int upper = mode.Width == 0 && !custom ? quality.TargetMbps(StreamQuality.WideFrameThreshold + 1) : lower;
        string target = lower == upper ? $"{lower} Mbps" : $"{lower}–{upper} Mbps, depending on resolution";
        QualityHint.Text = quality.Adaptive ? $"Wi-Fi adjusts bitrate up to {target}." : $"Encoder target {target}.";
        if (quality.Mode == "legacy") QualityHint.Text += " Previous quality will convert to Custom on connection.";
        else if (limited && lower < quality.TargetMbps(mode.Width, mode.Height, SelectedFps, false))
            QualityHint.Text = $"Limited to {lower} Mbps in Advanced display settings.";
        else if (limited && lower < quality.MaxBandwidth) QualityHint.Text += $" Limit is {quality.MaxBandwidth} Mbps.";
    }

    private void PresetChanged(object sender, SelectionChangedEventArgs e)
    {
        if (refreshing || busy || QuickPreset.SelectedIndex < 0) return;
        if (QuickPreset.SelectedIndex == 0)
        {
            SaveOfflineEdits();
            UpdateButtons();
            return;
        }
        var preset = (string)QuickPreset.SelectedItem;
        var next = PresetOptions(Preferences(), preset);
        int ceiling = receiverMaxFps > 0 ? receiverMaxFps : Math.Max(60, LastWorking?.Fps ?? 60);
        int rejected = next.Resolution == "native" ? RejectedRates() : 0;
        int fps = next.Fps <= 30 ? next.Fps : new[]{60,90,120}.LastOrDefault(rate =>
            availableRates.Contains(rate) && rate <= next.Fps && rate <= ceiling &&
            (rejected & (1 << (rate / 30 - 2))) == 0, 60);
        ShowPreferences(next with { Fps = fps }, IsWifi);
        SaveOfflineEdits();
        UpdateButtons();
    }

    private int RejectedRates()
    {
        int mask = 0;
        foreach (var result in report?.Results ?? [])
        {
            if (result.Stable || result.Mode.Resolution is not ("native" or "half")) continue;
            int index = Array.IndexOf(new[]{60,90,120}, result.Mode.Fps);
            if (index >= 0) mask |= 1 << (index + (result.Mode.Resolution == "half" ? 3 : 0));
        }
        return mask;
    }

    private static DisplayPreferences PresetOptions(DisplayPreferences current, string preset) => current with
    {
        Preset = preset, Resolution = preset switch { "Gaming" => "scale75", "Balanced" => "scale85", "Power Saving" => "half", _ => "native" },
        Fps = preset switch { "Gaming" or "Max" => 120, "Balanced" => 0, "Power Saving" => 30, _ => 60 },
        Latency = preset == "Gaming" ? "fast" : "balanced", Eco = preset is "Office" or "Power Saving",
        ImageSettings = current.ImageSettings! with { Mode = preset switch { "Creative" => "high", "Max" => "maximum", _ => "auto" } }
    };

    private void CancelEdits_Click(object sender, RoutedEventArgs e)
    {
        ShowPreferences(ActivePreferences(), IsWifi);
        UpdateButtons();
    }

    private void ShowEncodingDetail(int bitrate)
    {
        string target = adaptiveEncoding ? $"Adaptive Wi-Fi · {bitrate} Mbps target" : $"{bitrate} Mbps target";
        if (IsUsb && usbLink != null)
            target = $"USB {usbLink} \u00b7 {(adaptiveEncoding ? "Auto \u00b7 " : "")}{bitrate} Mbps target";
        LiveEncoder.Visibility = Visibility.Visible;
        EncodingDetail.Text = encoderStatus is null
            ? target
            : $"{encoderStatus.Label} · {target}";
    }
    private void SetEncoderFallback(string message)
    {
        EncoderFallback.Text = message;
        EncoderFallback.Visibility = message.Length == 0 ? Visibility.Collapsed : Visibility.Visible;
    }
    private void ResetMetrics(){
        rendered = false;
        ClearStreamMetrics();
        streamingSize=null;
        WifiQualityStatus.Text="";
        ActiveTarget.Text="No active stream";
        LiveEncoder.Visibility = Visibility.Collapsed;
        EncodingDetail.Text="No active encoder";
        encoderStatus=null;
        SetEncoderFallback("");
        adaptiveEncoding=false;
    }
    protected override void OnPreviewKeyDown(KeyEventArgs e)
    {
        base.OnPreviewKeyDown(e);
        if (!e.Handled && Keyboard.Modifiers == ModifierKeys.Control)
            e.Handled = NavigateShortcut(e.Key);
    }

    private bool NavigateShortcut(Key key)
    {
        var page = key switch
        {
            Key.D1 => DashboardNav, Key.D2 => SettingsNav,
            Key.D3 => DiagnosticsNav, Key.D4 => AboutNav, _ => null
        };
        if (page == null) return false;
        page.IsChecked = true;
        page.Focus();
        return true;
    }

    private void Navigation_Checked(object sender, RoutedEventArgs e)
    {
        if (Status == null) return;
        string page = (string)((RadioButton)sender).Tag;
        var current = page switch { "Settings" => SettingsPage, "Diagnostics" => DiagnosticsPage, "About" => AboutPage, _ => DashboardPage };
        foreach (var panel in new[] { DashboardPage, SettingsPage, DiagnosticsPage, AboutPage })
            panel.Visibility = panel == current ? Visibility.Visible : Visibility.Collapsed;
        PageTitle.Text = page == "About" ? "About addiDisplay" : page;
        ContentScroll.ScrollToTop();
        if (current == DiagnosticsPage) GuideMethod.SelectedIndex = Transport.SelectedIndex;
        if (current == SettingsPage && IsLoaded) _ = RefreshSettingsAsync();
    }

    private void UpdateGlobalStatus()
    {
        string method = SelectedMethod == "usb" ? "USB" : ConnectionMethodLabel;
        string status = setupOperation ?? (connectionState switch
        {
            ConnectionState.Streaming => $"Streaming via {method}",
            ConnectionState.Connecting => $"Connecting via {method}",
            ConnectionState.Ready when IsWifi => "Listening for Wi-Fi connection",
            ConnectionState.Paused => "Auto-connect paused",
            ConnectionState.Disconnected => "Device disconnected",
            ConnectionState.Detected => Badge.Text,
            ConnectionState.Error => $"{method} connection failed",
            _ => "No device connected"
        });
        if (GlobalStatus.Text != status) GlobalStatus.Text = status;
    }

    private void FadeIn(UIElement element, double initial, int milliseconds)
    {
        if (!IsLoaded || !SystemParameters.ClientAreaAnimation) return;
        element.BeginAnimation(OpacityProperty, new DoubleAnimation(initial, 1, TimeSpan.FromMilliseconds(milliseconds))
        {
            FillBehavior = FillBehavior.Stop
        });
    }

    private void Diagnostics_Click(object sender,RoutedEventArgs e)=>DiagnosticsNav.IsChecked=true;
    private void OpenAboutLink_Click(object sender, RoutedEventArgs e) => OpenLink((string)((Button)sender).Tag);

    private void OpenLink(string address)
    {
        try { Process.Start(new ProcessStartInfo(address) { UseShellExecute = true }); }
        catch (Exception error)
        {
            if (DiagnosticsPage.Visibility == Visibility.Visible) ShowGuideError("Could not open a browser. Try the link again.");
            else ShowToast("Could not open a browser.", error: true);
            SessionLog.Write("Opening external link: " + error.Message);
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
        CompactSettings = width < 760;
        SidebarColumn.Width = new GridLength(compact ? 64 : 186);
        DeviceCard.Padding = new Thickness(compact ? 16 : 24);
        foreach (var label in new FrameworkElement[] { BrandName, DashboardLabel, SettingsLabel, DiagnosticsLabel, AboutLabel, ThemeLabel, ThemeChevron })
            label.Visibility = compact ? Visibility.Collapsed : Visibility.Visible;
        VersionLabel.Margin = new Thickness(compact ? 0 : 12, 8, 0, 0);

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
        try{var bounds=RestoreBounds;Directory.CreateDirectory(SessionLog.DirectoryPath);File.WriteAllText(WindowPreferencesPath,JsonSerializer.Serialize(new WindowPreferences(bounds.Left,bounds.Top,bounds.Width,bounds.Height,trayWindowState==WindowState.Maximized)));}
        catch(Exception error){SessionLog.Write("Window preferences: "+error.Message);}
    }
}
