using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using AddiDisplay.Server;

internal static class Program {
    private static void LoadFixtureResources()
    {
        // WPF posts Application startup when constructed. The fixture supplies its own window.
        var hooks = Dispatcher.CurrentDispatcher.Hooks;
        DispatcherOperation? startup = null;
        void CaptureStartup(object? sender, DispatcherHookEventArgs e)
        {
            if (e.Operation.Priority == DispatcherPriority.Send) startup = e.Operation;
        }
        hooks.OperationPosted += CaptureStartup;
        App app;
        try { app = new App(); }
        finally { hooks.OperationPosted -= CaptureStartup; }
        if (startup?.Abort() != true) throw new InvalidOperationException("Could not isolate the fixture from application startup.");
        app.InitializeComponent();
    }

    [STAThread]
    private static int Main(string[] args){
        if (BenchmarkFixture.IsChild) return BenchmarkFixture.Host(args);
        if (Environment.GetEnvironmentVariable("ADDIDISPLAY_SMOKE_ANDROID_INSTALL") is string installFixture && args.Length != 0)
            return RunAndroidInstallFixture(installFixture, args);
        if (args is ["version"] && Environment.GetEnvironmentVariable("ADDIDISPLAY_SMOKE_ADB") != null)
        {
            Console.WriteLine("Android Debug Bridge version 1.0.41");
            return 0;
        }
        if (args is ["devices", "-l"] && Environment.GetEnvironmentVariable("ADDIDISPLAY_SMOKE_ADB") is string fixture)
        {
            File.WriteAllText(Path.Combine(fixture, $"poll-{Environment.ProcessId}"), "");
            Thread.Sleep(120);
            Console.WriteLine("List of devices attached\nfixture unauthorized model:Test_Android");
            return 0;
        }
        LoadFixtureResources();
        var window=new MainWindow(Array.Empty<string>());
        var output=Path.GetFullPath(args.FirstOrDefault()??"out/ui-review");Directory.CreateDirectory(output);
        T Named<T>(string name)=>(T)window.FindName(name);
        void Check(bool value,string message){if(!value)throw new Exception(message);}
        void Invoke(string name,params object[] values)=>typeof(MainWindow).GetMethod(name,BindingFlags.NonPublic|BindingFlags.Instance)!.Invoke(window,values);
        void Field(string name,object value)=>typeof(MainWindow).GetField(name,BindingFlags.NonPublic|BindingFlags.Instance)!.SetValue(window,value);
        Field("settingsPath",Path.Combine(output,"fixture-settings.json"));
        Field("settings",new SavedSettings());
        Field("profiles",new Dictionary<string,DisplayPreferences>());
        string[] labels = ["USB accessory", "Wi-Fi", "ADB"];
        var dashboardMethods = Named<ListBox>("Transport");
        Check(dashboardMethods.Items.Cast<string>().SequenceEqual(labels) &&
              Named<ListBox>("GuideMethod").Items.Cast<string>().SequenceEqual(labels),
              "Dashboard and Diagnostics must match the Android connection order.");
        var initialMethod = dashboardMethods.SelectedItem;
        foreach (var (label, id) in new[] { ("USB accessory", "usb"), ("Wi-Fi", "wifi"), ("ADB", "adb") })
        {
            dashboardMethods.SelectedItem = label;
            Invoke("SaveProfile");
            var savedMethod = (SavedSettings)typeof(MainWindow).GetField("settings", BindingFlags.NonPublic | BindingFlags.Instance)!.GetValue(window)!;
            Check(savedMethod.Transport == id, $"{label} must keep its saved transport ID.");
        }
        dashboardMethods.SelectedItem = initialMethod;
        Console.WriteLine("PASS: USB accessory, Wi-Fi, ADB order and saved transport IDs.");
        string legacyPath = Path.Combine(output, Guid.NewGuid().ToString("N") + ".json");
        File.WriteAllText(legacyPath, """{"Fps":90,"Quality":"high"}""");
        Field("settingsPath",legacyPath);
        Invoke("SaveProfile");
        Invoke("SaveSettings");
        Check(File.ReadAllText(legacyPath + ".pre-0.8.0") == """{"Fps":90,"Quality":"high"}""",
            "Preserve legacy settings before the first save.");
        Field("settingsPath",Path.Combine(output,"fixture-settings.json"));
        Field("settings",new SavedSettings());
        Field("profiles",new Dictionary<string,DisplayPreferences>());
        var qualityMode = Named<ComboBox>("QualityMode");
        var manual = Named<Slider>("ManualTarget");
        var bandwidthSlider = Named<Slider>("MaxBandwidth");
        var limit = Named<CheckBox>("LimitBitrate");
        var bitrateControls = Named<StackPanel>("BitrateControls");
        var adaptive = Named<CheckBox>("AdaptiveQuality");
        var oldTarget = new DisplayPreferences(null, "half", 90, ImageSettings: StreamQuality.Automatic);
        Check(!MainWindow.NeedsNewReceiver(oldTarget), "Legacy targets must remain available.");
        foreach (var newMode in new[] { oldTarget with { Resolution = "scale85", Fps = 0 },
            oldTarget with { Resolution = "scale75", Fps = 120 }, oldTarget with { Fps = 30 } })
        {
            var retry = MainWindow.CompatibilityMode(newMode);
            Check(MainWindow.NeedsNewReceiver(newMode) && !MainWindow.NeedsNewReceiver(retry) &&
                retry.Resolution == "native" && retry.Fps == 60 && retry.ImageSettings == newMode.ImageSettings,
                "Compatibility retry must retain quality and use the original receiver's mode set.");
        }
        var encoderMethod = Named<ComboBox>("EncoderMethod");
        var latencyMethod = Named<ComboBox>("LatencyMethod");
        Check(MainWindow.InstalledVersionCode("  versionCode=13 minSdk=31\nversionName=0.7.6-preview.3") == 13 &&
              MainWindow.InstalledVersionCode("versionCode=14\nversionName=0.8.0-preview.1") == 14 &&
              MainWindow.InstalledVersionCode("versionCode=15") == 15 &&
              MainWindow.InstalledVersionCode("Unable to find package") == null, "ADB must use numeric version codes.");
        Check(manual.Minimum==3 && manual.Maximum==120 && bandwidthSlider.Minimum==3 && bandwidthSlider.Maximum==120,
            "Slider bounds must match the native host limits");
        Invoke("RestoreProfile","usb");
        Invoke("UpdateButtons");
        Check(encoderMethod.Items.Count == 5 && Equals(encoderMethod.SelectedValue, "auto"),
            "Legacy and new connection profiles must default to Auto with five encoder options.");
        Check(qualityMode.SelectedIndex==0 && bandwidthSlider.Value==120 && !adaptive.IsChecked.GetValueOrDefault() &&
            limit.IsChecked==false && bitrateControls.Visibility==Visibility.Collapsed &&
            !Named<TextBlock>("QualityHint").Text.Contains("Mbps"),
            "New wired profiles should start with automatic quality");
        Check(!System.Text.Json.JsonSerializer.Deserialize<SavedSettings>("{\"Fps\":120}")!.AllowPublicWifi,"Legacy settings must keep Public firewall access opt-in");
        Check(!System.Text.Json.JsonSerializer.Deserialize<SavedSettings>("{\"Fps\":120}")!.NativeTouch,"Existing settings must keep native touch opt-in");
        Check(System.Text.Json.JsonSerializer.Deserialize<SavedSettings>("{\"Fps\":120}")!.Theme == "dark",
            "Existing settings must retain the previous dark appearance");
        var theme = Named<Button>("ThemeButton");
        var apply = Named<StackPanel>("PendingChanges");
        Color ColorOf(Brush brush) => ((SolidColorBrush)brush).Color;
        Color Palette(string name) => ColorOf((Brush)window.FindResource(name));
        void VerifyContrast()
        {
            double Luminance(Color c) => .2126 * c.ScR + .7152 * c.ScG + .0722 * c.ScB;
            foreach (var (text, fill) in new[] {
                ("Ink","Background"), ("Ink","Card"), ("Muted","Sidebar"), ("Muted","ControlBg"),
                ("Muted","SelectedBg"), ("Accent","SelectedBg"), ("Success","Card"), ("Warning","Card"),
                ("Error","Card"), ("Error","DangerFill"), ("OnAccent","PrimaryFill"), ("OnAccent","PrimaryHover") })
            {
                var a = Luminance(Palette(text));
                var b = Luminance(Palette(fill));
                Check((Math.Max(a,b)+.05)/(Math.Min(a,b)+.05) >= 4.5, $"Low text contrast for {text} on {fill}");
            }
        }
        var themeChoices = theme.ContextMenu.Items.Cast<MenuItem>().ToDictionary(item=>(string)item.Tag);
        void ChooseTheme(string preference) => themeChoices[preference].RaiseEvent(new RoutedEventArgs(MenuItem.ClickEvent));
        Invoke("SetTheme", "dark", false);
        Invoke("UpdateButtons");
        var touchMethod=Named<ComboBox>("TouchMethod");
        Check(touchMethod.Items.Cast<ComboBoxItem>().Select(item => item.Content).SequenceEqual(new[] { "Windows Touch", "Pointer" }),
            "Windows must offer exactly Windows Touch and Pointer.");
        var usesPointer = typeof(SavedSettings).GetProperty("UsesPointer", BindingFlags.NonPublic | BindingFlags.Instance)!;
        bool PointerSetting(SavedSettings value) => (bool)usesPointer.GetValue(value)!;
        Check(PointerSetting(new(NativeTouch: true, TouchMethod: "hid")) &&
            PointerSetting(new(NativeTouch: true)) && PointerSetting(new(NativeTouch: true, TouchMethod: "pointer")) &&
            !PointerSetting(new(NativeTouch: true, TouchMethod: "windows")) && !PointerSetting(new()),
            "Existing HID selections must migrate to Pointer and Windows Touch must keep its selection.");
        Check(Named<StackPanel>("TouchOptions").Visibility == Visibility.Collapsed &&
            Named<ToggleButton>("NativeTouch").IsChecked == false, "Touch settings must be hidden when disabled.");
        Field("settings", new SavedSettings(NativeTouch: true, TouchMethod: "windows"));
        touchMethod.SelectedIndex=0;Invoke("UpdateButtons");
        Check(Named<TextBlock>("TouchMethodDetail").Text.Contains("multitouch") &&
            Named<ToggleButton>("TouchQuick").IsChecked == true, "Windows Touch must describe multitouch.");
        Field("settings", new SavedSettings(NativeTouch: true, TouchMethod: "pointer"));
        touchMethod.SelectedIndex=1;Invoke("UpdateButtons");
        Check(Named<TextBlock>("TouchMethodDetail").Text.Contains("mouse pointer") &&
            window.FindName("HidDriverRow") == null, "Pointer must describe mouse behavior.");
        Field("settings", new SavedSettings());
        touchMethod.SelectedIndex=0;Invoke("UpdateButtons");
        var parsePackages = typeof(MainWindow).GetMethod("ParseDriverPackages", BindingFlags.NonPublic | BindingFlags.Static)!;
        var package = ((bool Checked, bool Found, Version? Version))parsePackages.Invoke(null, [
            "Datei: AddiDisplay.inf\r\nTreiberversion: 10/27/2026 0.1.3.0\r\n\r\nDatei: addidisplay.inf\r\nTreiberversion: 10/28/2026 0.2.0.0\r\n\r\nDatei: unrelated.inf\r\nTreiberversion: 10/29/2026 4.0.0.0\r\n", "AddiDisplay.inf"])!;
        Check(package.Checked && package.Found && package.Version == new Version(0, 2, 0, 0),
            "The driver store check must select only the newest version of the matching INF.");
        var confirmedSwitch = new ConfirmedSwitch { IsChecked = true };
        bool requested = false;
        confirmedSwitch.ToggleRequested += (_, _) => requested = true;
        var toggleProvider = (System.Windows.Automation.Provider.IToggleProvider)
            new System.Windows.Automation.Peers.ToggleButtonAutomationPeer(confirmedSwitch);
        toggleProvider.Toggle();
        Check(requested && confirmedSwitch.IsChecked == true,
            "Requesting a USB service change must retain the confirmed state until setup finishes.");
        Check(StreamQuality.FromPreset("unknown",false)==new StreamQuality(),"Unknown saved quality must have a safe fallback");
        Check(StreamQuality.FromPreset("high",false).TargetMbps(3200)==80 && StreamQuality.FromPreset("maximum",false).TargetMbps(1600)==72,
            "Migrated presets must match the host bitrate policy");
        Check(new StreamQuality(1, 3).Resolve(3200).Manual == 3 &&
              new StreamQuality(100, 18).Resolve(3200).Manual == 18 &&
              new StreamQuality(100).Resolve(1600).Manual == 72, "Legacy migration must use the negotiated width and preserve the cap");
        Check(new StreamQuality(Mode:"custom", Manual:120).Arguments().SequenceEqual(new[]{"--streaming-quality","custom","--target-mbps","120"}),
            "Manual targets must not include automatic caps.");
        Check(new[]{60,90,120}.Select(fps => StreamQuality.Automatic.TargetMbps(3200,2136,fps)).SequenceEqual(new[]{40,54,67}) &&
              new[]{60,90,120}.Select(fps => StreamQuality.Automatic.TargetMbps(1600,1068,fps)).SequenceEqual(new[]{16,22,27}),
              "Automatic quality curve must agree with the native host.");
        void State(string state){var type=typeof(MainWindow).GetNestedType("ConnectionState",BindingFlags.NonPublic)!;Invoke("SetConnection",Enum.Parse(type,state));Invoke("UpdateButtons");}
        void Capture(string name,int width,int height,double scale=1){
            // No HWND or Loaded event: these checks never enumerate USB, install drivers, or start a stream.
            window.Width=width;window.Height=height;
            Invoke("LayoutNavigation",(double)width);
            var content=(FrameworkElement)window.Content;
            window.Dispatcher.Invoke(() => { }, DispatcherPriority.Render);
            content.InvalidateMeasure();
            content.Measure(new Size(width,height));
            content.Arrange(new Rect(0,0,width,height));
            content.UpdateLayout();
            var bitmap=new RenderTargetBitmap((int)(width*scale),(int)(height*scale),96*scale,96*scale,PixelFormats.Pbgra32);bitmap.Render(content);
            var png=new PngBitmapEncoder();png.Frames.Add(BitmapFrame.Create(bitmap));using var file=File.Create(Path.Combine(output,name+".png"));png.Save(file);
        }
        State("Waiting");
        Check(Named<Button>("StartButton").Content.Equals("Connect") && Named<Button>("StartButton").Visibility==Visibility.Visible,
            "A manual Connect action must be available while background discovery runs");
        Check(Named<Button>("StopButton").IsEnabled && Named<Button>("StopButton").Content.Equals("Pause auto-connect"),
            "Automatic detection must be pausable before a device appears");
        Field("paused",true);
        ((Task)typeof(MainWindow).GetMethod("RunConnectionAsync",BindingFlags.NonPublic|BindingFlags.Instance)!.Invoke(window,new object[]{false,false,false})!).GetAwaiter().GetResult();
        Check(Named<TextBlock>("Badge").Text=="Paused" && ColorOf(Named<TextBlock>("Badge").Foreground)==Palette("Muted") &&
            Named<TextBlock>("GlobalStatus").Text=="Auto-connect paused" &&
            Named<Button>("StartButton").Content.Equals("Connect") &&
            Named<Button>("StopButton").Visibility==Visibility.Collapsed,"Pausing must stop discovery and leave Connect available");
        Field("paused",false);State("Waiting");
        Invoke("ShowWiredStatus");
        Check(Named<Button>("UsbRepairButton").IsEnabled,"USB package repair must be available even before discovery succeeds");
        Field("busy",true);Invoke("UpdateButtons");
        Check(!Named<Button>("UsbRepairButton").IsEnabled,"USB repair must not overlap another operation");
        Field("busy",false);Invoke("UpdateButtons");
        Capture("dashboard-empty",1060,830);
        Check(Named<StackPanel>("ConnectionSteps").Visibility==Visibility.Visible &&
            Named<ItemsControl>("SetupSteps").Items.Count==3 && Named<StackPanel>("LiveMetrics").Visibility==Visibility.Collapsed,
            "Show three setup steps instead of blank metrics before connecting.");
        // Use the discovery guard to select a fixture without triggering device IO.
        Field("refreshing",true);
        Named<ComboBox>("Devices").ItemsSource=new[]{new AndroidDevice("test-device","device","Test Android tablet")};
        Named<ComboBox>("Devices").SelectedIndex=0;
        Named<ListBox>("Transport").SelectedItem="ADB";
        Named<ComboBox>("Resolution").ItemsSource=ModeChoice.ForSize(2560,1600);Named<ComboBox>("Resolution").SelectedIndex=0;
        Named<ComboBox>("FrameRate").SelectedItem="60 FPS";
        Invoke("SyncDeviceCard");State("Ready");
        Named<TextBlock>("DeviceDetail").Text="USB connected · 2560 × 1600 native · reported by Android";
        Named<TextBlock>("Status").Text="Unlock your Android device to show the display.";
        Check(Named<TextBlock>("DeviceName").Text=="Test Android tablet" && Named<TextBlock>("DeviceSummary").Text=="ADB · 2560 × 1600",
            "The device panel must show the wired model, method, and available resolution together");
        Check(Named<ComboBox>("Devices").Visibility==Visibility.Collapsed,"One device must not show a selector");
        var primary = Named<Button>("StartButton");
        Check(ColorOf(primary.Foreground) == Colors.White && ColorOf(primary.Background) == Palette("PrimaryFill"),
            "Connect must use a solid blue fill with white text");
        Check(ColorOf(window.Foreground) == Palette("Ink"), "Window text must inherit the dark palette");
        Capture("dashboard-ready",1060,830);
        Check(Named<TextBlock>("StepsTitle").Text.Contains("ADB"), "Setup instructions must follow the transport.");
        using var owner=Process.GetCurrentProcess();Field("host",owner);
        Field("activeResolution","native");Field("activeFps",60);Field("activeDevice","test-device");
        State("Connecting");
        var badge = Named<TextBlock>("Badge");
        Check(ColorOf(badge.Foreground)==Palette("Warning"),"Connecting must use the warning color");
        Check(Named<ListBox>("Transport").IsEnabled,"Waiting on Android permission must allow protocol changes");
        Check(Named<Button>("StopButton").IsEnabled && Named<Button>("StopButton").Content.Equals("Cancel connection"),"Connecting must remain cancellable");
        Invoke("ProcessLine","Connected: 2560x1600 @ 60 HEVC",false,owner);
        Check(!((SavedSettings)typeof(MainWindow).GetField("settings",BindingFlags.NonPublic|BindingFlags.Instance)!.GetValue(window)!).SetupComplete,
            "Connected alone must never confirm a working profile.");
        Check(badge.Text=="Streaming" && ColorOf(badge.Foreground)==Palette("Success") &&
            Named<Button>("StopButton").Content.Equals("Disconnect") && ColorOf(Named<Button>("StopButton").Background)==Palette("DangerFill"),
            "Host confirmation must use semantic streaming and disconnect colors");
        Invoke("ProcessLine","Display recovery: waiting",false,owner);
        Check(Named<TextBlock>("Status").Text.Contains("Restoring") && badge.Text=="Streaming",
            "A desktop change must preserve the video session while recovery is pending.");
        Invoke("ProcessLine","Display recovery: stopped",false,owner);
        Check(Named<TextBlock>("Status").Text.Contains("Disconnect and Connect") && Named<Button>("StopButton").IsEnabled,
            "A failed display recovery needs an accessible manual reconnect.");
        Invoke("ProcessLine","Display recovery: restored",false,owner);
        Check(Named<TextBlock>("Status").Text.Contains("restored") && badge.Text=="Streaming",
            "A replacement frame should clear the display warning.");
        Check(Named<TextBlock>("TargetFps").Text=="Target 60 FPS" && Named<Sparkline>("FpsGraph").Target==60,
            "The FPS readout and reference line must show the negotiated target");
        Check(Named<TextBlock>("PerformanceStatus").Text=="Waiting for data" && Named<Sparkline>("LatencyGraph").SampleCount==0,
            "A newly connected device must wait for measured telemetry");
        Invoke("ProcessLine","frames=1 avg_fps=55.2 captured_fps=41.1 Mbps=8.14",false,owner);
        Check(Named<TextBlock>("ActualFps").Text==55.2.ToString("F0") && Named<TextBlock>("VideoMbps").Text==8.14.ToString("F1") &&
            Named<TextBlock>("RenderLatency").Text=="—","Older host counters must populate only the metrics they provide");
        for (int i=0; i<30; i++)
        {
            string sample = FormattableString.Invariant($"frames={i + 2} avg_fps=50 captured_fps=30 recent_fps={54 + (i % 9) * 0.7} recent_capture_fps=42.1 encode_ms={4.5 + (i % 4) * 0.4} Mbps=20 sample_s={(i + 1) * 3.1} recent_mbps={23.0 + (i % 7) * 2.63}");
            Invoke("ProcessLine", sample, false, owner);
        }
        Check(Named<TextBlock>("RenderLatency").Text=="—" && Named<Sparkline>("LatencyGraph").SampleCount==0,
            "Host encoder samples alone must never populate round trip latency.");
        for (int i=1; i<=96; i++)
            Invoke("ProcessLine",$"Presentation: latency=1 render_roundtrip_us={60000 + i * 100} elapsed_us={i * 1000000}",false,owner);
        Invoke("ProcessLine","frames=32 recent_fps=58.8 recent_capture_fps=42.1 encode_ms=5.3 Mbps=20 sample_s=96.1 recent_mbps=38.27",false,owner);
        Check(Named<TextBlock>("ActualFps").Text==58.8.ToString("F0") && Named<TextBlock>("CapturedFps").Text==42.1.ToString("F0") &&
            Named<TextBlock>("RenderLatency").Text==69.6.ToString("F1") && Rows("PipelineStats").Contains("Encode latency, Value = "+5.3.ToString("F1")+" ms") &&
            Named<TextBlock>("VideoMbps").Text==38.27.ToString("F1") &&
            Named<TextBlock>("PerformanceStatus").Text=="Live", "Performance must show the host's recent samples and live state");
        Check(new[]{"FpsGraph","BandwidthGraph"}.All(name=>Named<Sparkline>(name).SampleCount==20) &&
            Named<Sparkline>("LatencyGraph").SampleCount==61 &&
            Named<Sparkline>("FpsGraph").Maximum==72 && Named<Sparkline>("LatencyGraph").Maximum==200 && Named<Sparkline>("BandwidthGraph").Maximum==144,
            "The graphs must use fixed ranges and retain only samples within the same 60-second window");
        Invoke("ProcessLine","frames=33 recent_fps=Infinity encode_ms=-1 Mbps=broken",false,owner);
        Check(Named<TextBlock>("ActualFps").Text==58.8.ToString("F0") && Named<TextBlock>("RenderLatency").Text==69.6.ToString("F1"),
            "Malformed or non-finite metric fields must be ignored");
        Invoke("ProcessLine","Touch: Windows could not send pointer input (error 5).",false,owner);
        Check(Named<TextBlock>("TouchState").Text.Contains("pointer input")&&Named<TextBlock>("Badge").Text=="Streaming",
            "A pointer injection failure must appear in Settings while video remains streaming");
        ChooseTheme("light");
        Check(badge.Text == "Streaming" && ColorOf(badge.Foreground) == Palette("Success") &&
            ColorOf(Named<Sparkline>("FpsGraph").Stroke) == Palette("Accent"),
            "Changing theme must recolor the active status without changing the connection");
        Check(ColorOf(primary.Foreground) == Colors.White && ColorOf(window.Foreground) == Palette("Ink"),
            "Light mode must apply readable text and primary action colors");
        Check(File.ReadAllText(Path.Combine(output,"fixture-settings.json")).Contains("\"Theme\":\"light\"") &&
            themeChoices["light"].IsChecked && Equals(theme.ToolTip,"Choose theme (Light)"),"The theme menu must save and indicate the current selection");
        Capture("dashboard-light", 1060, 830);
        Check(Named<StackPanel>("ConnectionSteps").Visibility==Visibility.Collapsed &&
            Named<StackPanel>("LiveMetrics").Visibility==Visibility.Visible,
            "Replace the setup steps with stream metrics on connection.");
        Check(Grid.GetColumn(Named<Border>("PerformanceCard"))==2 && Grid.GetRow(Named<Border>("PerformanceCard"))==0 &&
            Math.Abs(Named<Border>("DisplayCard").ActualWidth-Named<Border>("PerformanceCard").ActualWidth)<2 &&
            Named<Expander>("AdvancedStatistics").TranslatePoint(new Point(), Named<Grid>("DashboardColumns")).Y >
                Named<Expander>("BenchmarkPanel").TranslatePoint(new Point(), Named<Grid>("DashboardColumns")).Y &&
            Named<Expander>("BenchmarkPanel").TranslatePoint(new Point(), Named<Grid>("DashboardColumns")).Y >
                Named<Grid>("DashboardColumns").ActualHeight,
            "Keep the two main cards balanced and place the benchmark and technical statistics below them.");
        Capture("dashboard-light-compact", 640, 520);
        Check(Grid.GetColumn(Named<Border>("PerformanceCard"))==0 && Grid.GetRow(Named<Border>("PerformanceCard"))==1 &&
            Named<TextBlock>("ThemeLabel").Visibility==Visibility.Collapsed && theme.ActualWidth>30 && Named<Button>("ArrangeDisplaysButton").ActualWidth>100,
            "Compact layouts must stack the cards and keep the theme button available");
        Invoke("NavigateShortcut", System.Windows.Input.Key.D2);
        Capture("settings-light", 1060, 830);
        VerifyContrast();
        var options = Named<ListBox>("ThemeOptions");
        Check(Named<RadioButton>("SettingsNav").IsChecked == true && Equals(options.SelectedValue, "light"),
            "Ctrl+2 must lead to Settings with the sidebar's current theme.");
        options.SelectedIndex = 1;
        VerifyContrast();
        Check(themeChoices["dark"].IsChecked && ColorOf(window.Background)==Palette("Background") &&
            ColorOf(theme.ContextMenu.Background)==Palette("Card") &&
            ColorOf(Named<CheckBox>("Startup").Foreground)==Palette("Ink") &&
            File.ReadAllText(Path.Combine(output,"fixture-settings.json")).Contains("\"Theme\":\"dark\""),
            "Settings must save the theme and recolor controls and menus immediately.");
        options.SelectedIndex = 0;
        Check(themeChoices["light"].IsChecked, "Switching back to light must update the sidebar.");
        Invoke("NavigateShortcut", System.Windows.Input.Key.D1);
        Check(Named<RadioButton>("DashboardNav").IsChecked == true, "Ctrl+1 must return to Dashboard.");
        ChooseTheme("system");
        var windowsLight = (bool)typeof(MainWindow).GetMethod("SystemPrefersLight", BindingFlags.NonPublic|BindingFlags.Static)!.Invoke(null, null)!;
        Check(themeChoices["system"].IsChecked && !themeChoices["light"].IsChecked && File.ReadAllText(Path.Combine(output,"fixture-settings.json")).Contains("\"Theme\":\"system\"") &&
            window.Resources.MergedDictionaries[0].Source.OriginalString.EndsWith(windowsLight ? "Light.xaml" : "Dark.xaml"),
            "System mode must save the preference and use the Windows palette");
        ChooseTheme("dark");
        Check(themeChoices["dark"].IsChecked && ColorOf(badge.Foreground) == Palette("Success"), "Switching back must restore the dark theme");
        Capture("dashboard-dark", 1060, 830);
        Check(!Named<ListBox>("Transport").IsEnabled && Named<TextBlock>("GlobalStatus").Text=="Streaming via ADB",
            "The Dashboard must lock its transport during an active stream and show the session in the global status.");
        Check(!Named<Button>("InstallAndroidButton").IsEnabled, "The Android installer must be unavailable during a stream.");
        Check(apply.Visibility==Visibility.Collapsed,"Unchanged stream must hide Apply");
        Named<ComboBox>("FrameRate").SelectedItem="120 FPS";Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible && Named<Button>("ApplyButton").IsEnabled && Named<Button>("StartButton").Visibility==Visibility.Collapsed,
            "An FPS edit must enable Apply without changing the device actions");
        Named<ComboBox>("Resolution").SelectedIndex=1;Invoke("UpdateButtons");
        Check(Named<TextBlock>("DeviceSummary").Text=="ADB · 2560 × 1600","A pending resolution edit must leave the actual stream size on the device card");
        Named<ComboBox>("Resolution").SelectedIndex=0;Invoke("UpdateButtons");
        Capture("dashboard-pending",1060,830);
        Check(!Named<ScrollViewer>("ContentScroll").IsAncestorOf(apply), "Pending actions must stay available when scrolling.");
        Named<Button>("CancelEdits").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Check(Equals(Named<ComboBox>("FrameRate").SelectedItem,"60 FPS"), "Cancel must discard pending FPS edits.");
        Field("receiverMaxFps", 120);
        var quick = Named<ComboBox>("QuickPreset");
        quick.SelectedItem = "Max";
        Check(Equals(Named<ComboBox>("FrameRate").SelectedItem,"120 FPS") && Named<ComboBox>("Resolution").SelectedIndex == 0 &&
            qualityMode.SelectedIndex == 4 && Named<CheckBox>("EcoMode").IsChecked == false,
            "Max must select Native 120 and Maximum quality.");
        Named<Button>("CancelEdits").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Field("receiverMaxFps", 90);
        quick.SelectedItem = "Max";
        Check(Equals(Named<ComboBox>("FrameRate").SelectedItem,"90 FPS") && Named<TextBlock>("PresetHint").Text.Contains("fallback"),
            "Max must fall back to the receiver ceiling.");
        quick.SelectedItem = "Power Saving";
        Check(Equals(Named<ComboBox>("FrameRate").SelectedItem,"30 FPS") &&
            Named<ComboBox>("Resolution").SelectedItem is ModeChoice { Key: "half" } &&
            Named<CheckBox>("EcoMode").IsChecked == true, "Power Saving must select Half at 30 FPS with Eco.");
        quick.SelectedItem = "Balanced";
        Check(Equals(Named<ComboBox>("FrameRate").SelectedItem,"Auto") &&
            Named<ComboBox>("Resolution").SelectedItem is ModeChoice { Key: "scale85" }, "Balanced must use 85% and Auto.");
        quick.SelectedItem = "Office";
        Check(Named<CheckBox>("EcoMode").IsChecked == true && qualityMode.SelectedIndex == 0, "Office must save power.");
        quick.SelectedItem = "Creative";
        Check(Named<CheckBox>("EcoMode").IsChecked == false && qualityMode.SelectedIndex == 3, "Creative must prioritize quality.");
        Named<ComboBox>("QuickPreset").SelectedItem = "Gaming";
        Check(Equals(Named<ComboBox>("FrameRate").SelectedItem,"90 FPS") && Named<ComboBox>("Resolution").SelectedItem is ModeChoice { Key: "scale75" } &&
              Named<TextBlock>("PresetHint").Text.Contains("fallback") && Equals(latencyMethod.SelectedValue,"fast"),
              "Gaming must show the supported fallback before Apply.");
        Named<Button>("CancelEdits").RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        Named<ComboBox>("FrameRate").SelectedItem="60 FPS";Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Collapsed,"Reverting settings must hide Apply");
        qualityMode.SelectedIndex=3;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible && Named<Button>("ApplyButton").IsEnabled,"Quality-only changes must enable Apply");
        Check(Named<TextBlock>("QualityHint").Text.Contains("41 Mbps"),
            "A quality edit must update the target for the negotiated resolution");
        qualityMode.SelectedIndex=0;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Collapsed,"Reverting quality must hide Apply");
        limit.IsChecked=true;
        bandwidthSlider.Value=11;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible && Named<TextBlock>("BandwidthValue").Text.Contains("11 Mbps") &&
            bitrateControls.Visibility==Visibility.Visible && bandwidthSlider.Visibility==Visibility.Visible &&
            Named<TextBlock>("QualityHint").Text.Contains("Limited to 11 Mbps"),"A bandwidth-only edit must enable Apply and cap the target");
        Named<Expander>("AdvancedDisplay").IsExpanded=true;
        Capture("dashboard-limited",1060,1400);
        Named<Expander>("AdvancedDisplay").IsExpanded=false;
        qualityMode.SelectedIndex=5;Invoke("UpdateButtons");
        Check(limit.Visibility==Visibility.Collapsed && bandwidthSlider.Visibility==Visibility.Collapsed &&
            manual.Visibility==Visibility.Visible && Named<TextBlock>("QualityHint").Text.Contains("40 Mbps"),
            "Custom must show only its own target and ignore the automatic limit.");
        qualityMode.SelectedIndex=0;limit.IsChecked=false;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Collapsed && bitrateControls.Visibility==Visibility.Collapsed &&
            !Named<TextBlock>("QualityHint").Text.Contains("11 Mbps"),"Disabling the limit must ignore the old slider value.");
        Invoke("ProcessLine","Encoder: backend=NVENC slots=4 preset=P1 quality=custom bitrate_mbps=40",false,owner);
        Check(Named<TextBlock>("EncodingDetail").Text.Contains("NVIDIA NVENC P1") && Named<TextBlock>("EncodingDetail").Text.Contains("40 Mbps"),
            "The active encoder preset and target must come from the host confirmation.");
        Invoke("ProcessLine","Encoder: backend=Intel slots=4 quality=custom bitrate_mbps=40",false,owner);
        Invoke("ProcessLine","Encoder fallback: NVENC P3: adapter unavailable.",false,owner);
        Check(Named<TextBlock>("EncodingDetail").Text.Contains("Intel Media Foundation") &&
            Named<TextBlock>("EncoderFallback").Visibility == Visibility.Visible &&
            Named<TextBlock>("EncoderFallback").Text.Contains("adapter unavailable"),
            "The dashboard must show the active fallback encoder and the reason for fallback.");
        foreach(var scale in new[]{1.0,1.25,1.5,2.0})Capture($"dashboard-scale-{scale:0.00}",1060,830,scale);
        Capture("dashboard-compact",640,600);Capture("dashboard-minimum",640,520);Capture("dashboard-wide",1600,900);
        foreach (var (page, key) in new[] { ("Settings", System.Windows.Input.Key.D2),
            ("Diagnostics", System.Windows.Input.Key.D3), ("About", System.Windows.Input.Key.D4) })
        {
            Invoke("NavigateShortcut", key);
            Check(Named<StackPanel>(page+"Page").Visibility==Visibility.Visible,"Navigation must show "+page);
            Capture(page.ToLowerInvariant(),1060,830);
            Capture(page.ToLowerInvariant()+"-compact",640,600);
            ChooseTheme("light");
            Capture(page.ToLowerInvariant()+"-light-compact",640,520,2);
            if (page == "Settings")
            {
                var notice = Named<TextBlock>("UsbFileTransferNotice");
                var scroll = Named<ScrollViewer>("ContentScroll");
                scroll.ScrollToVerticalOffset(notice.TranslatePoint(new Point(), scroll).Y + scroll.VerticalOffset - 96);
                Capture("settings-usb-compact", 640, 520);
                Check(notice.ActualHeight > 0 && notice.Text.Contains("USB file transfer is unavailable") &&
                    System.Windows.Automation.AutomationProperties.GetHelpText(Named<ToggleButton>("UsbServerToggle")) == notice.Text,
                    "Settings must show the file transfer restriction and expose it to assistive technology.");
                scroll.ScrollToTop();
            }
            ChooseTheme("dark");
        }
        var developer = Named<Button>("DeveloperProfileButton");
        var sponsor = Named<Button>("SponsorButton");
        Check(developer.Visibility == Visibility.Visible && developer.ActualWidth > 0 &&
            Equals(developer.Content, "AndiArvy on GitHub") &&
            Equals(developer.Tag, "https://github.com/AndiArvy"), "About must show the developer's GitHub profile");
        Check(sponsor.Visibility == Visibility.Visible && sponsor.ActualWidth > 0 &&
            Equals(sponsor.Content, "GitHub Sponsors") &&
            Equals(sponsor.Tag, "https://github.com/sponsors/AndiArvy"), "About must show the GitHub Sponsors button");
        var kofi = Named<Button>("KofiButton");
        Check(kofi.Visibility == Visibility.Visible && kofi.ActualWidth > 0 &&
            Equals(kofi.Content, "Support on Ko-fi") &&
            Equals(kofi.Tag, "https://ko-fi.com/andiarvy"), "About must show the Ko-fi button");
        Invoke("ProcessLine","Session: fixture disconnect",true,owner);
        Check(badge.Text=="Connection failed" && ColorOf(badge.Foreground)==Palette("Error"),"Errors must use the error status and color");
        Check(Named<TextBlock>("ActualFps").Text=="—" && Named<TextBlock>("RenderLatency").Text=="—" &&
            Named<TextBlock>("VideoMbps").Text=="—" && Named<TextBlock>("PerformanceStatus").Text=="No active stream" &&
            new[]{"FpsGraph","LatencyGraph","BandwidthGraph"}.All(name=>Named<Sparkline>(name).SampleCount==0) &&
            Named<Sparkline>("FpsGraph").Target==0,"Errors must clear stale metrics, traces, and target");
        Check(Named<Button>("RecoveryButton").Visibility==Visibility.Visible,"Errors must provide recovery");
        Field("host",null!);
        Named<ComboBox>("Devices").ItemsSource=new[]{new AndroidDevice("a","unauthorized","Device A"),new AndroidDevice("b","device","Device B")};Named<ComboBox>("Devices").SelectedIndex=0;
        State("Detected");Invoke("SyncDeviceCard");Invoke("ShowWiredStatus");
        Check(Named<ComboBox>("Devices").Visibility==Visibility.Visible,"Multiple devices must allow switching");
        Check(Named<TextBlock>("Status").Text.Contains("allow USB debugging"),"Unauthorized devices must show the Android permission step");
        Named<ComboBox>("Devices").SelectedIndex=1;Named<ListBox>("Transport").SelectedItem="USB accessory";
        Field("usbStateKnown",true);Field("usbEnabled",false);Invoke("SyncDeviceCard");
        Check(Named<Button>("UsbSetupButton").Visibility==Visibility.Visible,"Direct USB must offer one-time driver setup from the Dashboard");
        Field("usbEnabled",true);Invoke("SyncDeviceCard");
        Check(Named<Button>("UsbSetupButton").Visibility==Visibility.Collapsed,"Installed USB driver must hide its setup action");
        Check(Named<ToggleButton>("UsbServerToggle").IsChecked == true &&
            Named<TextBlock>("UsbServiceStatus").Text == "Enabled", "The switch must reflect the confirmed USB driver status.");
        Named<ListBox>("Transport").SelectedItem="Wi-Fi";Field("usbEnabled",false);
        Named<ComboBox>("Devices").ItemsSource=null;
        Named<ComboBox>("Resolution").ItemsSource=new[]{new ModeChoice("native","Native · auto size",1,0,0)};Named<ComboBox>("Resolution").SelectedIndex=0;
        Field("host",owner);
        Invoke("SyncDeviceCard");State("Ready");
        Check(Named<Button>("StartButton").Visibility==Visibility.Collapsed,"Wi-Fi is a listening mode without a Start action");
        Check(Named<StackPanel>("WifiCard").Visibility==Visibility.Visible,"Wi-Fi pairing controls belong to the Wi-Fi mode");
        Check(Named<StackPanel>("WiredCard").Visibility==Visibility.Collapsed,"Wi-Fi does not need a USB device selector");
        Check(!Named<Button>("WifiPairButton").IsEnabled&&Named<StackPanel>("WifiPairingPanel").Visibility==Visibility.Collapsed,"Pairing secrets must stay hidden until a server is started and QR requested");
        Invoke("RestoreProfile","wifi");
        Invoke("UpdateButtons");
        Check(adaptive.Visibility==Visibility.Visible && adaptive.IsChecked==true && qualityMode.SelectedIndex==0 &&
            limit.IsChecked==false && bitrateControls.Visibility==Visibility.Collapsed &&
            Named<TextBlock>("QualityHint").Text.Contains("Wi-Fi"),"New Wi-Fi profiles must use adaptive Auto without a user limit.");
        Invoke("ShowPreferences",new DisplayPreferences(null,"native",60,Quality:"auto"),true,true);
        Invoke("UpdateButtons");
        Check(adaptive.IsChecked==true && limit.IsChecked==true && bandwidthSlider.Value==12 &&
            Named<TextBlock>("QualityHint").Text.Contains("8–12 Mbps"),"Saved legacy Wi-Fi Auto must keep its adaptive 8–12 Mbps policy.");
        Invoke("RestoreProfile","wifi");
        qualityMode.SelectedIndex=2;
        limit.IsChecked=true;
        bandwidthSlider.Value=18;
        latencyMethod.SelectedValue = "adaptive";
        encoderMethod.SelectedValue = "nvenc-p3";
        Invoke("SaveProfile");Invoke("SaveSettings");
        var saved = System.Text.Json.JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(Path.Combine(output,"fixture-settings.json")))!;
        Check(saved.Profiles!["wifi"].ImageSettings==new StreamQuality(33,18,true,"balanced"),"Wi-Fi sliders and adaptive state must persist together");
        Check(saved.Profiles["wifi"].Encoder == "nvenc-p3", "The preferred encoder must persist with the Wi-Fi profile.");
        Check(saved.Profiles["wifi"].Latency == "adaptive", "Latency must persist per transport.");
        var oldProfile = System.Text.Json.JsonSerializer.Deserialize<DisplayPreferences>("{\"Resolution\":\"native\",\"Fps\":60,\"Quality\":\"wireless\"}")!;
        saved.Profiles["usb"] = oldProfile;
        Field("profiles",saved.Profiles);
        Named<ListBox>("Transport").SelectedItem="USB accessory";Invoke("RestoreProfile","usb");
        Check(qualityMode.SelectedIndex==5 && bandwidthSlider.Value==12 && limit.IsChecked==true && adaptive.IsChecked==false,
            "An old fixed Wi-Fi preset must migrate to its original target even in a wired profile");
        Check(Equals(encoderMethod.SelectedValue, "auto"), "A wired profile must keep its own encoder selection.");
        Check(Equals(latencyMethod.SelectedValue,"balanced"),"Old profiles default to Balanced.");
        Named<ListBox>("Transport").SelectedItem="Wi-Fi";Invoke("RestoreProfile","wifi");
        Check(qualityMode.SelectedIndex==2 && bandwidthSlider.Value==18 && limit.IsChecked==true && adaptive.IsChecked==true,"Switching back must restore the saved Wi-Fi settings");
        Check(Equals(encoderMethod.SelectedValue, "nvenc-p3"), "Restoring Wi-Fi must restore its preferred encoder.");
        Field("host",owner);
        Field("wifiDeviceName","Wi-Fi tablet");
        Field("activeImageSettings",new StreamQuality(33,18,true,"balanced"));
        Field("activeDevice",null!);
        Field("activeEncoder","nvenc-p3");
        Field("activeLatency","adaptive");
        Check(Equals(latencyMethod.SelectedValue,"adaptive"),"Restore the Wi-Fi preset.");
        latencyMethod.SelectedValue="fast";Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible,"A preset change alone must enable Apply.");
        latencyMethod.SelectedValue="adaptive";
        var ecoMode = Named<CheckBox>("EcoMode");
        ecoMode.IsChecked=true;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible,"Eco mode changes require Apply.");
        ecoMode.IsChecked=false;
        adaptive.IsChecked=false;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible,"Changing only Wi-Fi adaptation must enable Apply");
        adaptive.IsChecked=true;Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Collapsed,"Reverting Wi-Fi adaptation must hide Apply");
        encoderMethod.SelectedValue = "nvenc-p1";Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Visible,"Changing the encoder by itself must enable Apply.");
        encoderMethod.SelectedValue = "nvenc-p3";Invoke("UpdateButtons");
        Check(apply.Visibility==Visibility.Collapsed,"Restoring the active encoder choice must hide Apply.");
        Check(Named<TextBlock>("DeviceName").Text=="Wi-Fi tablet" && Named<TextBlock>("DeviceSummary").Text=="Wi-Fi",
            "A Wi-Fi client's name and connection method must appear in the shared device panel");
        State("Streaming");
        Invoke("ProcessLine","Encoder: backend=NVENC slots=4 quality=auto bitrate_mbps=8",false,owner);
        Invoke("ProcessLine","Wi-Fi metrics: rendered_millifps=57700 bitrate_mbps=6",false,owner);
        string Rows(string name) => string.Join(" ", Named<ItemsControl>(name).Items.Cast<object>());
        Check(!Named<Expander>("AdbInstallOptions").IsExpanded &&
            Named<Button>("ShowApkButton").IsVisible == Named<StackPanel>("SettingsPage").IsVisible,
            "Manual installation should be available before developer options.");
        Invoke("ProcessLine","Presentation: p95_us=16700 p99_us=33000 drops=7 lead_us=27000 latency=1",false,owner);
        Check(Named<TextBlock>("PresentationStats").Text.Contains("Ultra Low Latency") &&
              Rows("TimingRows").Contains("Android drops, Value = 7"),"Show the active receiver preset and counters.");
        Invoke("ProcessLine","Presentation: p95_us=16667 p99_us=16667 drops=0 lead_us=27777 latency=3 render_roundtrip_us=45200",false,owner);
        Check(Named<TextBlock>("PresentationStats").Text.Contains("Adaptive") && Named<TextBlock>("RenderLatency").Text==45.2.ToString("F1") &&
              Rows("TimingRows").Contains("Render round trip, Value = "+45.2.ToString("F1")+" ms"),"Show the acknowledged frame duration.");
        Invoke("ProcessLine","Wi-Fi metrics: rendered_millifps=57700 bitrate_mbps=6",false,owner);
        Field("streamingSize","2560 × 1600");
        Named<TextBlock>("ActiveTarget").Text = "2560 × 1600 @ 60";
        Invoke("ProcessLine","Presentation: latency=3 window_us=1000000 cause=decoding fresh_millifps=48200 queue_frames=6 host_drops=1 android_drops=5 drops=7 render_roundtrip_us=45200 max_gap_us=33000 new_missed=1",false,owner);
        Check(Named<TextBlock>("SessionSummaryText").Text.Contains("6 drops") &&
              Rows("SessionRows").Contains(48.2.ToString("F1")), "Session report must separate fresh FPS and count both kinds of drops.");
        Named<Expander>("SessionSummary").IsExpanded = Named<Expander>("AdvancedStatistics").IsExpanded = true;
        Invoke("NavigateShortcut", System.Windows.Input.Key.D1);
        Named<ScrollViewer>("ContentScroll").ScrollToBottom();
        Capture("report-compact", 640, 840, 1.5);
        Named<ScrollViewer>("ContentScroll").ScrollToTop();
        Named<Expander>("SessionSummary").IsExpanded = Named<Expander>("AdvancedStatistics").IsExpanded = false;
        string usbStats = Named<TextBlock>("PresentationStats").Text + Rows("FrameRows") + Rows("TimingRows");
        Check(usbStats.Contains("Likely decoder delay") && usbStats.Contains("6 frames") && usbStats.Contains("Android 5"),
              "Show the USB finding with queue and window drop evidence.");
        Invoke("ProcessLine","Presentation: latency=3 window_us=1001000 cause=uneven missed=241 new_missed=6",false,owner);
        Check(Named<TextBlock>("PresentationStats").Text.Contains("Uneven frame intervals") &&
              Rows("TimingRows").Contains("Long intervals, Value = 6"),"Show per-window gaps.");
        Invoke("ProcessLine","Presentation: latency=3 window_us=1001000 cause=copy copy_us=14760 peak_copy_us=16370",false,owner);
        Check(Named<TextBlock>("PresentationStats").Text.Contains("Likely GPU copy delay") &&
              Rows("FrameRows").Contains(14.76.ToString("F1")),"Show GPU copy timing.");
        Check(Named<TextBlock>("StreamAdvice").Text.Contains("GPU copy"), "Show actionable copy advice.");
        Invoke("ProcessLine","Presentation: latency=0 window_us=1001000 cause=ok thermal=3",false,owner);
        Check(Named<TextBlock>("StreamAdvice").Text.Contains("temperature"), "Show thermal warnings even with steady delivery.");
        Invoke("ProcessLine","Presentation: latency=0 window_us=1001000 cause=idle",false,owner);
        Check(Named<TextBlock>("PresentationStats").Text.Contains("Eco idle") &&
              !Named<TextBlock>("PresentationStats").Text.Contains("Likely"),"Clear the previous finding on idle.");
        Invoke("ProcessLine","Presentation: latency=3 drops=2",false,owner);
        Check(!Named<TextBlock>("PresentationStats").Text.Contains("USB Accessory"),"Older feedback clears USB details.");
        Check(Named<TextBlock>("RenderLatency").Text=="—","Older feedback must clear stale render latency.");
        foreach (var invalid in new[]{"0", "-10", "Infinity", "bad", "10000001"})
        {
            Invoke("ProcessLine","Presentation: latency=0 render_roundtrip_us=62500",false,owner);
            Invoke("ProcessLine","Presentation: latency=0 render_roundtrip_us="+invalid,false,owner);
            Check(Named<TextBlock>("RenderLatency").Text=="—","Invalid render samples must leave a gap.");
        }
        Check(Named<StackPanel>("AndroidFpsMetric").Visibility == Visibility.Visible &&
            Named<TextBlock>("ActualFps").FontSize < Named<TextBlock>("AndroidRenderFps").FontSize &&
            Named<TextBlock>("AndroidRenderFps").Text==57.7.ToString("F0")&&Named<TextBlock>("EncodingDetail").Text.Contains("6 Mbps"),
            "The Wi-Fi dashboard must display Android callback FPS and the updated target");
        Invoke("ResetMetrics");
        Check(Equals(Named<Expander>("SessionSummary").Header,"Previous session report"), "Keep the report after disconnect.");
        Check(Named<TextBlock>("AndroidRenderFps").Text=="—" && Named<StackPanel>("AndroidFpsMetric").Visibility == Visibility.Collapsed,
            "Reconnect must clear Android callback FPS");
        Invoke("ShowWifiWaiting",false);Invoke("UpdateButtons");
        Check(Named<TextBlock>("DeviceName").Text=="Android device","The device panel must clear the previous Wi-Fi client name");
        Named<RadioButton>("DashboardNav").IsChecked=true;
        Capture("dashboard-wifi",640,520);
        Field("host",null!);
        Named<ListBox>("Transport").SelectedItem="ADB";Invoke("UpdateButtons");
        Check(Named<StackPanel>("WifiCard").Visibility==Visibility.Collapsed,"Wi-Fi controls must hide in USB modes");
        Invoke("RestoreProfile","adb");
        Check(adaptive.Visibility==Visibility.Collapsed && adaptive.IsChecked==false,"Adaptive bitrate must be limited to Wi-Fi");
        BenchmarkFixture.Verify(window, output, Capture);
        Named<ListBox>("Transport").SelectedItem="ADB";
        Invoke("RestoreProfile","adb");
        State("Waiting");
        VerifyIdleDiscovery(window, output);
        VerifyAndroidInstaller(window, output);
        VerifyStreamingClose(output);
        Capture("diagnostic-results-dark", 1060, 830);
        ChooseTheme("light");
        Capture("diagnostic-results-light-compact", 640, 780, 1.5);
        if (OperatingSystem.IsWindowsVersionAtLeast(10,0,22000) && !SystemParameters.HighContrast)
        {
            new WindowInteropHelper(window).EnsureHandle();
            try
            {
                var applyCaption = typeof(MainWindow).GetMethod("TryUpdateTitleBar", BindingFlags.NonPublic|BindingFlags.Instance)!;
                foreach (string preference in new[]{"light", "dark"})
                {
                    ChooseTheme(preference);
                    Check((bool)applyCaption.Invoke(window,null)!, $"DWM must accept the {preference} caption palette");
                }
                Console.WriteLine("PASS: DWM accepted caption, caption text and border colors in both palettes.");
            }
            finally { Field("closing",true); window.Close(); }
        }
        Console.WriteLine("PASS: semantic connection states, device details and actions, stable discovery, profile and slider behavior, fixed-window telemetry, three theme choices, recovery, navigation, compact/wide layouts and DPI fixtures.");
        return 0;
    }

    private static void VerifyStreamingClose(string output)
    {
        var window = new MainWindow(["--auto-start", "--transport", "usb"])
        {
            ShowInTaskbar = false, ShowActivated = false, WindowState = WindowState.Normal,
            WindowStartupLocation = WindowStartupLocation.Manual, Left = -30000, Top = -30000
        };
        const BindingFlags members = BindingFlags.NonPublic | BindingFlags.Instance;
        FieldInfo Field(string name) => typeof(MainWindow).GetField(name, members)!;
        void Pump() => window.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
        void ChooseClose(string label)
        {
            _ = window.Dispatcher.BeginInvoke(DispatcherPriority.Background, () =>
            {
                var dialog = window.OwnedWindows.Cast<Window>().Single();
                var body = (StackPanel)dialog.Content;
                var actions = (WrapPanel)body.Children[^1];
                var button = actions.Children.OfType<Button>().Single(button => Equals(button.Content, label));
                var peer = new System.Windows.Automation.Peers.ButtonAutomationPeer(button);
                ((System.Windows.Automation.Provider.IInvokeProvider)peer).Invoke();
            });
            window.Close();
            Pump();
        }

        Field("settingsPath").SetValue(window, Path.Combine(output, "fixture-settings.json"));
        Field("paused").SetValue(window, true);
        try
        {
            window.Show();
            Pump();
            VerifyEncoderLabels(window);
            var quick = (ComboBox)window.FindName("QuickPreset");
            quick.SelectedItem = "Creative";
            ((ComboBox)window.FindName("QualityMode")).SelectedIndex = 1;
            if (quick.SelectedIndex != 0) throw new Exception("Editing a preset must select Custom.");
            using (var owner = Process.GetCurrentProcess())
            {
                Field("host").SetValue(window,owner);
                Field("rendered").SetValue(window,true);
                foreach (bool keep in new[]{true,false})
                {
                    _ = window.Dispatcher.BeginInvoke(DispatcherPriority.Background, () =>
                    {
                        var dialog = window.OwnedWindows.Cast<Window>().Single();
                        var body = (StackPanel)dialog.Content;
                        var actions = (WrapPanel)body.Children[^1];
                        if (keep) ((Button)actions.Children[0]).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                        else dialog.Close();
                    });
                    var result = typeof(MainWindow).GetMethod("KeepLayout", members)!.Invoke(window, [owner]);
                    if (!Equals(result,keep) || Field("layoutDialog").GetValue(window) != null)
                        throw new Exception("Layout confirmation failed or leaked a dialog.");
                }
                var previous = new DisplayPreferences(null, "half", 90, ImageSettings: StreamQuality.Automatic, Placement: "below");
                var saved = new SavedSettings(Working: new() { ["usb"] = previous });
                Field("settings").SetValue(window, saved);
                Field("automaticKey").SetValue(window, null);
                foreach (var reason in new[] { "timeout", "disconnect", "reconnect" })
                {
                    Field("activePlacement").SetValue(window, "left");
                    Field("restartHost").SetValue(window, false);
                    if (reason != "timeout")
                        _ = window.Dispatcher.BeginInvoke(DispatcherPriority.Background, () =>
                        {
                            bool lost = reason == "disconnect";
                            typeof(MainWindow).GetMethod("ProcessLine", members)!.Invoke(window,
                                [lost ? "Session: cable disconnected" : "Connected: 1280x800 @ 60 HEVC", lost, owner]);
                        });
                    var elapsed = Stopwatch.StartNew();
                    typeof(MainWindow).GetMethod("ConfirmRender", members)!.Invoke(window, [owner]);
                    if (reason == "timeout" && elapsed.ElapsedMilliseconds < 15000 ||
                        reason != "timeout" && elapsed.ElapsedMilliseconds > 5000 ||
                        !Equals(Field("restartHost").GetValue(window), true) ||
                        !Equals(Field("rendered").GetValue(window), false) ||
                        !Equals(Field("firstFrameDeadline").GetValue(window), 0L) ||
                        Field("layoutDialog").GetValue(window) != null ||
                        !Equals(typeof(MainWindow).GetMethod("Preferences", members)!.Invoke(window, null), previous) ||
                        saved.Working!["usb"] != previous)
                        throw new Exception("Failed to roll back the display after " + reason);
                }
                Field("restartHost").SetValue(window,false);
                Field("host").SetValue(window,null);
                Field("rendered").SetValue(window,false);
            }
            Console.WriteLine("PASS: layout confirmation, dismissal, 15-second timeout, disconnect and session replacement.");
            var state = Field("connectionState");
            var streaming = Enum.Parse(state.FieldType, "Streaming");
            state.SetValue(window, streaming);
            ChooseClose("Cancel");
            if (!window.IsVisible || (bool)Field("closeRequested").GetValue(window)!)
                throw new Exception("Cancel must leave the streaming window open.");
            ChooseClose("Minimize to tray");
            if (window.IsVisible || !Equals(state.GetValue(window), streaming))
                throw new Exception("Minimize to tray must hide the window and preserve the streaming state.");
            var restore = typeof(MainWindow).GetMethod("RestoreFromTray", members)!;
            restore.Invoke(window, null);
            window.WindowState = WindowState.Minimized;
            Pump();
            if (window.IsVisible) throw new Exception("The title bar minimize action must hide the window.");
            restore.Invoke(window, null);
            if (!window.IsVisible || window.WindowState != WindowState.Normal)
                throw new Exception("Opening from the tray must restore the window state.");
            // Simulate a pending setup so the test can inspect the quit request without touching real settings.
            Field("busy").SetValue(window, true);
            ChooseClose("Close and stop streaming");
            if (!(bool)Field("closeRequested").GetValue(window)!)
                throw new Exception("Explicit close must request connection shutdown.");
        }
        finally
        {
            ((DispatcherTimer)Field("watcher").GetValue(window)!).Stop();
            Field("closing").SetValue(window, true);
            window.Close();
        }
        Console.WriteLine("PASS: streaming close choices, tray minimize, and restore.");
    }

    private static void VerifyEncoderLabels(MainWindow window)
    {
        static IEnumerable<string> VisibleText(DependencyObject element)
        {
            if (element is TextBlock { IsVisible: true } text) yield return text.Text;
            for (int index = 0; index < VisualTreeHelper.GetChildrenCount(element); ++index)
                foreach (var childText in VisibleText(VisualTreeHelper.GetChild(element, index)))
                    yield return childText;
        }

        var encoder = (ComboBox)window.FindName("EncoderMethod");
        ((Expander)window.FindName("AdvancedDisplay")).IsExpanded = true;
        encoder.SelectedValue = "nvenc-p1";
        window.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
        string[] expected = ["Auto", "NVIDIA NVENC P1", "NVIDIA NVENC P3", "Intel Media Foundation", "AMD Media Foundation"];
        var selection = VisibleText(encoder).ToArray();
        if (!selection.SequenceEqual(new[] { expected[1] }))
            throw new Exception($"The encoder field rendered [{string.Join(", ", selection)}]. Expected {expected[1]}.");

        encoder.IsDropDownOpen = true;
        try
        {
            window.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
            for (int index = 0; index < expected.Length; ++index)
            {
                var item = (ComboBoxItem)encoder.ItemContainerGenerator.ContainerFromIndex(index);
                var label = VisibleText(item).ToArray();
                if (!label.SequenceEqual(new[] { expected[index] }))
                    throw new Exception($"The encoder menu rendered [{string.Join(", ", label)}]. Expected {expected[index]}.");
            }
        }
        finally { encoder.IsDropDownOpen = false; }
        Console.WriteLine("PASS: selected encoder and all five dropdown items render their labels.");
    }

    private static int RunAndroidInstallFixture(string directory, string[] args)
    {
        string installed = Path.Combine(directory, "installed-device");
        switch (args)
        {
            case ["devices", "-l"]:
                Console.WriteLine("List of devices attached\nblocked unauthorized model:Locked_Tablet");
                if (File.Exists(Path.Combine(directory, "has-authorized-devices")))
                    Console.WriteLine("first device model:First_Tablet\nsecond device model:Second_Tablet");
                return 0;
            case ["-s", var serial, "shell", "dumpsys", "package", "dev.addidisplay"]:
                Console.WriteLine(File.Exists(installed) && File.ReadAllText(installed) == serial
                    ? $"versionCode={InstallerFixtureVersion("BundledAndroidVersionCode")} minSdk=31\nversionName={InstallerFixtureVersion()}" : "Unable to find package: dev.addidisplay");
                return 0;
            case ["-s", "second", "install", "-r", var apk] when apk == Path.Combine(directory, "addiDisplay.apk"):
                File.WriteAllText(installed, "second");
                Console.WriteLine("Performing Streamed Install\nSuccess");
                return 0;
            default:
                Console.Error.WriteLine("Unexpected ADB fixture command.");
                return 1;
        }
    }

    private static string InstallerFixtureVersion(string field = "BundledAndroidVersion") =>
        typeof(MainWindow).GetField(field, BindingFlags.Static | BindingFlags.NonPublic)!
            .GetValue(null)!.ToString()!;

    private static void VerifyAndroidInstaller(MainWindow window, string output)
    {
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
        string directory = Path.Combine(output, $"android install-{Guid.NewGuid():N}");
        Directory.CreateDirectory(directory);
        File.WriteAllText(Path.Combine(directory, "addiDisplay.apk"), "");
        string installed = Path.Combine(directory, "installed-device");
        typeof(MainWindow).GetField("root", flags)!.SetValue(window, directory);
        Environment.SetEnvironmentVariable("ADDIDISPLAY_SMOKE_ANDROID_INSTALL", directory);
        var install = typeof(MainWindow).GetMethod("InstallAndroidAppAsync", flags)!;
        var transport = (ListBox)window.FindName("Transport");
        transport.SelectedItem = "Wi-Fi";
        new WindowInteropHelper(window).EnsureHandle();

        Task StartInstall() => (Task)install.Invoke(window, null)!;
        async Task UseDialogAsync(bool accept)
        {
            Exception? dialogFailure = null;
            bool inspected = false;
            var probe = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(25) };
            probe.Tick += (_, _) =>
            {
                var dialog = window.OwnedWindows.Cast<Window>().FirstOrDefault(candidate => candidate.IsVisible &&
                    candidate.Title == "Install or update Android app");
                if (dialog == null) return;
                probe.Stop();
                try
                {
                    var body = (StackPanel)dialog.Content;
                    var picker = body.Children.OfType<ComboBox>().Single();
                    var confirm = body.Children.OfType<WrapPanel>().Single().Children.OfType<Button>()
                        .Single(button => Equals(button.Content, "Install via ADB"));
                    if (picker.Items.Count != 2 || picker.SelectedIndex >= 0 || confirm.IsEnabled ||
                        !body.Children.OfType<TextBlock>().Single().Text.Contains(InstallerFixtureVersion()))
                        throw new InvalidOperationException("The confirmation must show the bundled version and require a choice from authorized devices.");
                    inspected = true;
                    if (accept)
                    {
                        picker.SelectedIndex = 1;
                        if (!confirm.IsEnabled) throw new InvalidOperationException("The selected device must enable confirmation.");
                        confirm.RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
                    }
                    else dialog.DialogResult = false;
                }
                catch (Exception error)
                {
                    dialogFailure = error;
                    dialog.DialogResult = false;
                }
            };
            probe.Start();
            try { await StartInstall(); }
            finally { probe.Stop(); }
            if (dialogFailure != null) throw dialogFailure;
            if (!inspected) throw new InvalidOperationException("The Android installation confirmation did not open.");
        }

        var frame = new DispatcherFrame();
        Exception? failure = null;
        window.Dispatcher.InvokeAsync(async () =>
        {
            try
            {
                await StartInstall();
                var feedback = (TextBlock)window.FindName("SettingsFeedback");
                if (feedback.Visibility != Visibility.Visible || !feedback.Text.Contains("USB debugging prompt") || File.Exists(installed))
                    throw new InvalidOperationException("Unauthorized devices must receive guidance without an install.");

                File.WriteAllText(Path.Combine(directory, "has-authorized-devices"), "");
                await UseDialogAsync(accept: false);
                if (File.Exists(installed)) throw new InvalidOperationException("Cancel must leave Android untouched.");
                await UseDialogAsync(accept: true);
                var toast = (TextBlock)window.FindName("ToastMessage");
                if (File.ReadAllText(installed) != "second" || !toast.Text.Contains("installed on Second Tablet") || !Equals(transport.SelectedItem, "Wi-Fi"))
                    throw new InvalidOperationException("The installer must use the selected serial, verify its version, and keep the selected transport.");
            }
            catch (Exception error) { failure = error; }
            finally { frame.Continue = false; }
        });
        Dispatcher.PushFrame(frame);
        Environment.SetEnvironmentVariable("ADDIDISPLAY_SMOKE_ANDROID_INSTALL", null);
        if (failure != null) throw new InvalidOperationException("Android installer regression.", failure);
        Console.WriteLine("PASS: Android app installer authorization, target confirmation, cancel, selected-device install and version verification.");
    }

    private static void VerifyIdleDiscovery(MainWindow window, string output)
    {
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
        var timer = (DispatcherTimer)typeof(MainWindow).GetField("watcher", flags)!.GetValue(window)!;
        string fixture = Path.Combine(output, $"discovery-{Guid.NewGuid():N}");
        Directory.CreateDirectory(fixture);
        // Only the ADB fixture is executed. The empty host path lets prior controllers run discovery too.
        File.WriteAllText(Path.Combine(fixture, "addi-host.exe"), "");
        typeof(MainWindow).GetField("root", flags)!.SetValue(window, fixture);
        typeof(MainWindow).GetField("adb", flags)!.SetValue(window, Path.Combine(AppContext.BaseDirectory, "UiSmoke.exe"));
        Environment.SetEnvironmentVariable("ADDIDISPLAY_SMOKE_ADB", fixture);
        var selector = (ListBox)window.FindName("Transport");
        var progress = (ProgressBar)window.FindName("OperationProgress");
        var status = (TextBlock)window.FindName("Status");
        int selectorChanges = 0, progressChanges = 0;
        selector.IsEnabledChanged += (_, _) => selectorChanges++;
        var visibility = System.ComponentModel.DependencyPropertyDescriptor.FromProperty(UIElement.VisibilityProperty, typeof(ProgressBar));
        visibility.AddValueChanged(progress, (_, _) => progressChanges++);
        var frame = new DispatcherFrame();
        Exception? failure = null;
        timer.Interval = TimeSpan.FromMilliseconds(150);
        window.Dispatcher.InvokeAsync(async () =>
        {
            try
            {
                timer.Start();
                using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(10));
                while (Directory.EnumerateFiles(fixture, "poll-*").Count() < 3 || !status.Text.Contains("allow USB debugging"))
                    await Task.Delay(30, timeout.Token);

                if (selectorChanges != 0 || progressChanges != 0 || !selector.IsEnabled || progress.Visibility == Visibility.Visible)
                    throw new InvalidOperationException($"Device discovery changed controls or progress visibility ({selectorChanges}, {progressChanges}).");

                timer.Stop();
                var stop = (Button)window.FindName("StopButton");
                typeof(MainWindow).GetMethod("Stop_Click", flags)!.Invoke(window, [stop, new RoutedEventArgs(Button.ClickEvent)]);
                await Task.Delay(400, timeout.Token);
                if (((TextBlock)window.FindName("Badge")).Text != "Paused")
                    throw new InvalidOperationException("An in-flight device scan overwrote Pause.");

                ((RadioButton)window.FindName("DiagnosticsNav")).IsChecked = true;
                var method = (ListBox)window.FindName("GuideMethod");
                if (method.SelectedIndex != selector.SelectedIndex)
                    throw new InvalidOperationException("Diagnostics must open with the Dashboard method selected.");
                var runGuide = (Task)typeof(MainWindow).GetMethod("RunGuideAsync", flags)!.Invoke(window, null)!;
                if (!((TextBlock)window.FindName("GuideSummary")).Text.StartsWith("Checking "))
                    throw new InvalidOperationException("Diagnostics must display ongoing progress before the checks finish.");
                await runGuide.WaitAsync(timeout.Token);
                var export = (Button)window.FindName("ExportGuide");
                if (!export.IsEnabled || !((Button)window.FindName("CopyGuide")).IsEnabled ||
                    ((TextBlock)window.FindName("GuideTime")).Visibility != Visibility.Visible)
                    throw new InvalidOperationException("Completed checks must show the timestamp and enable report actions.");
                var json = (string)typeof(MainWindow).GetMethod("GuideReport", flags)!.Invoke(window, null)!;
                using var report = System.Text.Json.JsonDocument.Parse(json);
                var checks = report.RootElement.GetProperty("checks").EnumerateArray();
                if (!checks.Any(check => check.GetProperty("check").GetString() == "adb" && check.GetProperty("state").GetString() == "permission")
                    || !checks.Any(check => check.GetProperty("check").GetString() == "adbAvailability" && check.GetProperty("state").GetString() == "ready")
                    || !checks.Any(check => check.GetProperty("check").GetString() == "stream" && check.GetProperty("state").GetString() == "idle")
                    || checks.Any(check => check.GetProperty("check").GetString() is "network" or "wifiFirewall")
                    || report.RootElement.GetProperty("schema").GetInt32() != 3
                    || !report.RootElement.TryGetProperty("displayDriverVersion",out _)
                    || !report.RootElement.TryGetProperty("session",out _)
                    || json.Contains("Test_Android") || json.Contains("fixture") || json.Contains("addi-host.exe"))
                    throw new InvalidOperationException("Connection guide must explain ADB authorization and export only allowlisted check results.");
            }
            catch (Exception error) { failure = error; }
            finally { timer.Stop(); frame.Continue = false; }
        });
        Dispatcher.PushFrame(frame);
        Environment.SetEnvironmentVariable("ADDIDISPLAY_SMOKE_ADB", null);
        if (failure != null) throw new InvalidOperationException("Idle device discovery regression.", failure);
    }
}
