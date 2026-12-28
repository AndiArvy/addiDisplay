using AddiDisplay.Server;
using System.IO;
using System.Reflection;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;

internal static class BenchmarkFixture
{
    private const string Variable = "ADDIDISPLAY_BENCHMARK_FIXTURE";
    public static bool IsChild => Environment.GetEnvironmentVariable(Variable) == "1";

    public static int Host(string[] args)
    {
        if (args is ["--usb-list"])
        {
            Console.WriteLine("""[{"Path":"mock","Name":"Receiver","Accessory":true,"Serial":"tablet"},{"Path":"other","Name":"Phone","Accessory":false,"Serial":"phone"}]""");
            return 0;
        }
        string history = Path.Combine(AppContext.BaseDirectory, "adb-order.txt");
        if (args is ["-s", "tablet", ..])
        {
            if (args is [_, _, "shell", "dumpsys", "package", "dev.addidisplay"])
                Console.WriteLine("versionCode=18");
            else if (args is [_, _, "shell", "am", "force-stop", "dev.addidisplay"])
                File.AppendAllLines(history, ["stop"]);
            else if (args is [_, _, "reverse", "tcp:27183", "tcp:27183"])
                File.AppendAllLines(history, ["reverse"]);
            else if (args is [_, _, "shell", "am", "start", ..])
                File.AppendAllLines(history, ["start"]);
            return 0;
        }
        using var stop = new EventWaitHandle(false, EventResetMode.ManualReset, $"Local\\addiDisplayStop-{Environment.ProcessId}");
        if (!args.Contains("--usb") && args.Contains("--token"))
        {
            File.AppendAllLines(history, ["listen"]);
            Console.WriteLine("Listening on loopback:27183");
            return stop.WaitOne(TimeSpan.FromSeconds(30)) ? 0 : 1;
        }
        if (!args.Contains("--usb") || !args.Contains("mock")) return 2;
        string Option(string key) => args[Array.IndexOf(args, key) + 1];
        var width = Option("--resolution") == "native" ? 2560 : 1280;
        var rate = int.Parse(Option("--fps"));
        var preset = Option("--latency") == "adaptive" ? 3 : 0;
        var encoder = Option("--encoder") == "nvenc-p1" ? "P1" : "P3";
        if (!args.Contains("--live-touch") || Option("--placement") != "right" ||
            !args.Contains("--streaming-quality") || !Console.IsInputRedirected) return 3;
        _ = Task.Run(() =>
        {
            int value;
            while ((value = Console.Read()) >= 0)
                Console.WriteLine($"Touch: {(char)value}/{Environment.ProcessId}");
        });
        Console.WriteLine("Listening on native USB accessory");
        Console.WriteLine("Device: native_width=2560 native_height=1600 temporary_modes=1");
        Console.WriteLine($"Connected: {width}x{width * 5 / 8} @ {rate} HEVC");
        Console.WriteLine($"Encoder: backend=NVENC preset={encoder} quality=custom bitrate_mbps=24");
        if (rate == 120 && !args.Contains("--test-pattern"))
            return stop.WaitOne(TimeSpan.FromSeconds(30)) ? 0 : 1;
        for (int i = 0; i < 8; ++i)
        {
            int rendered = i < 2 ? 1 : rate;
            int tail = rate == 120 ? 45000 : 16000;
            Console.WriteLine($"Display metrics: rendered_millifps={rendered * 1000} bitrate_mbps=24");
            Console.WriteLine($"Presentation: latency={preset} window_us=1000000 cause=ok p99_us={tail} render_roundtrip_us=45000 host_drops=0 android_drops=0 new_missed=0");
        }
        return stop.WaitOne(TimeSpan.FromSeconds(30)) ? 0 : 1;
    }

    public static void Verify(MainWindow window, string output, Action<string,int,int,double> capture)
    {
        const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic;
        T Get<T>(string name) => (T)window.FindName(name);
        void Field(string name, object value) => typeof(MainWindow).GetField(name, flags)!.SetValue(window, value);
        void Call(string name, params object[] args) => typeof(MainWindow).GetMethod(name, flags)!.Invoke(window,args);
        static void Require(bool ok, string message) { if (!ok) throw new Exception(message); }
        string root = Directory.CreateDirectory(Path.Combine(output, $"bench-{Guid.NewGuid():N}")).FullName;
        foreach (string file in Directory.GetFiles(AppContext.BaseDirectory))
            if (Path.GetExtension(file) is ".dll" or ".json" || Path.GetFileName(file) == "UiSmoke.exe")
                File.Copy(file, Path.Combine(root, file.EndsWith(".exe") ? "addi-host.exe" : Path.GetFileName(file)));
        string path = Path.Combine(root, "settings.json");
        Field("settingsPath",path);
        Field("root",root);
        Field("settings",new SavedSettings());
        Field("profiles",new Dictionary<string,DisplayPreferences>());
        Field("usbStateKnown",true);
        Field("usbEnabled",true);
        Field("paused",false);
        var rate = Get<ComboBox>("FrameRate");
        var name = Get<ComboBox>("ProfileName");
        void Click(string button) => Get<Button>(button).RaiseEvent(new RoutedEventArgs(Button.ClickEvent));
        void Device(string serial) => Call("ApplyDeviceSnapshot", new List<AndroidDevice>{new(serial,"device","Same model")});
        Get<ListBox>("Transport").SelectedItem = "ADB";
        Call("RestoreProfile","adb");
        Device("tablet");
        rate.SelectedItem = "120 FPS";
        Call("SaveProfile");
        Device("phone");
        Require(Equals(rate.SelectedItem,"60 FPS"), "New device inherited a previous device's rate.");
        rate.SelectedItem = "90 FPS";
        Call("SaveProfile");
        Device("tablet");
        Require(Equals(rate.SelectedItem,"120 FPS"), "The returning tablet lost its settings.");
        Get<ListBox>("Transport").SelectedItem = "USB accessory";
        Call("RestoreProfile","usb");
        Require(Equals(rate.SelectedItem,"60 FPS"),"USB inherited the ADB profile.");
        Field("requestedSerial","mock");
        Call("ApplyDeviceSnapshot",new List<AndroidDevice>{new("mock","usb","Receiver"), new("other","usb","Phone")});
        Require(Get<ComboBox>("Devices").SelectedIndex == 0, "An explicit device must be honored.");
        Get<Expander>("ProfilePanel").IsExpanded = true;
        Get<Expander>("BenchmarkPanel").IsExpanded = true;
        var dispatcher = new DispatcherFrame();
        Exception? failure = null;
        Environment.SetEnvironmentVariable(Variable,"1");
        window.Dispatcher.InvokeAsync(async () =>
        {
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(25));
            async Task Ready()
            {
                while (!Get<Button>("BenchmarkButton").IsEnabled) await Task.Delay(25,timeout.Token);
            }
            try
            {
                Click("StartButton");
                await Ready();
                var host = (System.Diagnostics.Process)typeof(MainWindow).GetField("host", flags)!.GetValue(window)!;
                foreach (var command in new[] { "W", "P", "0" })
                {
                    var current = (SavedSettings)typeof(MainWindow).GetField("settings",flags)!.GetValue(window)!;
                    Call("UpdateTouch", current with { NativeTouch = command != "0", TouchMethod = command == "P" ? "pointer" : "windows" });
                    while (Get<TextBlock>("TouchState").Text != $"{command}/{host.Id}") await Task.Delay(25,timeout.Token);
                    Require(!host.HasExited && Get<Button>("BenchmarkButton").IsEnabled, "Touch changes must keep the same video session.");
                }
                foreach (int mode in new[] { 3, 2, 1, 0 })
                {
                    Call("ProcessLine", $"Touch mode: {mode}", false, host);
                    Require(Get<System.Windows.Controls.Primitives.ToggleButton>("TouchQuick").IsChecked == ((mode & 1) != 0) &&
                        Get<System.Windows.Controls.Primitives.ToggleButton>("NativeTouch").IsChecked == ((mode & 1) != 0) &&
                        Get<ComboBox>("TouchMethod").SelectedIndex == mode / 2, "Remote touch state did not reach both switches.");
                }
                await Task.Delay(100, timeout.Token);
                Require(Get<TextBlock>("TouchState").Text == $"0/{host.Id}", "Touch acknowledgments echoed into the pipe.");
                Console.WriteLine("PASS: live Windows Touch, Pointer and Off through a single host pipe.");
                Call("ProcessLine", "Device: native_width=2560 native_height=1600 temporary_modes=1 max_fps=60 rate_mask=4 mode_id=85 auto_fps=1", false, host);
                Call("ProcessLine", "Controls: preset=2 quality=0 eco=0 timing=0 cap=100 manual=40", false, host);
                Call("ProcessLine", "Connected: 2176x1360 @ 60 HEVC", false, host);
                Require(Equals(rate.SelectedItem,"Auto") && rate.Items.Count == 3 && !rate.Items.Contains("90 FPS"),
                    "An Android Auto session must keep Auto selected and hide unsupported rates.");
                Call("ProcessLine", "Device: native_width=2560 native_height=1600 temporary_modes=1 max_fps=120", false, host);
                Call("ProcessLine", "Controls: preset=5 quality=4 eco=0 timing=0 cap=100 manual=40", false, host);
                Call("ProcessLine", "Connected: 2560x1600 @ 120 HEVC", false, host);
                Require(Get<ComboBox>("QuickPreset").SelectedIndex == 5 && Equals(rate.SelectedItem,"120 FPS") &&
                    Get<ComboBox>("QualityMode").SelectedIndex == 4 && Get<Slider>("MaxBandwidth").Value == 100,
                    "Android Max did not reach the dashboard.");
                Call("ProcessLine", "Controls: preset=0 quality=3 eco=1 timing=3 cap=60 manual=35", false, host);
                Call("ProcessLine", "Connected: 1280x800 @ 90 HEVC", false, host);
                Require(Get<ComboBox>("QuickPreset").SelectedIndex == 0 && Equals(rate.SelectedItem,"90 FPS") &&
                    Get<ComboBox>("Resolution").SelectedItem is ModeChoice { Key: "half" } && Get<ComboBox>("QualityMode").SelectedIndex == 3 &&
                    Get<CheckBox>("EcoMode").IsChecked == true && Get<ComboBox>("LatencyMethod").SelectedIndex == 3,
                    "Android manual changes lost quality, Eco or timing.");
                Call("ProcessLine", "Connected: 2560x1600 @ 60 HEVC", false, host);
                Call("ProcessLine", "Display metrics: rendered_millifps=60000 bitrate_mbps=24", false, host);
                Call("ProcessLine", "Presentation: latency=0 window_us=1000000 cause=ok p99_us=16000 render_roundtrip_us=45000 host_drops=0 android_drops=0 new_missed=0", false, host);
                await Ready();
                Click("BenchmarkButton");
                Click("CancelBenchmark");
                await Ready();
                Require(Get<TextBlock>("BenchmarkStatus").Text.Contains("canceled") && Equals(rate.SelectedItem,"60 FPS"),
                    "Cancel must return to the original mode.");
                Click("BenchmarkButton");
                await Ready();
                var settings = JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(path))!;
                var report = settings.Benchmarks?.Values.SingleOrDefault();
                Require(report?.Results.Length == 4 && report.Best?.Mode.Fps == 90 &&
                    report.Results.All(r => r.Rendered == r.Mode.Fps), "Reject high p99 and ignore startup windows. " + Get<TextBlock>("BenchmarkStatus").Text);
                Require((report! with { Results = report.Results.Where(r => r.Mode.Fps == 120).ToArray() }).Best == null,
                    "An unstable result must not produce a recommendation.");
                Require(settings.Working?.Values.Single().Fps == 60 && settings.Fps == 60 && Equals(rate.SelectedItem,"60 FPS"), "Benchmark persisted a temporary mode.");
                name.Text = "Desk";
                Click("SaveNamed");
                capture("benchmark", 1060, 1120, 1);
                Require(!Get<Expander>("BenchmarkDetails").IsExpanded && Get<ItemsControl>("BenchmarkRows").Items.Count == 4,
                    "Keep technical results below the recommendation.");
                Get<Expander>("BenchmarkDetails").IsExpanded = true;
                Get<ScrollViewer>("ContentScroll").ScrollToBottom();
                capture("benchmark-compact", 640, 960, 1);
                Get<ScrollViewer>("ContentScroll").ScrollToTop();
                Get<Expander>("BenchmarkDetails").IsExpanded = false;
                Click("ApplyBenchmark");
                await Ready();
                Require(Equals(rate.SelectedItem,"90 FPS"),"Apply should select 90 FPS.");
                Click("UndoProfile");
                await Ready();
                Require(Equals(rate.SelectedItem,"60 FPS"),"Undo should restore 60 FPS.");
                rate.SelectedItem = "120 FPS";
                name.Text = "Desk";
                Click("LoadNamed");
                Require(Equals(rate.SelectedItem,"60 FPS") && Get<TextBlock>("BenchmarkSummary").Text.Contains("90 FPS"),
                    "Named profile lost the saved recommendation.");
                Click("RemoveNamed");
                Require(name.Items.Count == 0,"Deleting a named profile failed.");
                Console.WriteLine("PASS: device isolation, cancel, benchmark sampling, scoring, persistence, apply and revert.");
                async Task Watch() => await (Task)typeof(MainWindow).GetMethod("WatchConnectionAsync", flags)!.Invoke(window,null)!;
                object? Read(string key) => typeof(MainWindow).GetField(key, flags)!.GetValue(window);
                var usbHost = (System.Diagnostics.Process)Read("host")!;
                Call("ProcessLine", "Waiting for Android USB accessory permission/connection...", false, usbHost);
                Call("ProcessLine", "AOA start request 53 unconfirmed: Windows error 31", false, usbHost);
                Require(Get<TextBlock>("Status").Text.Contains("Windows to detect"), "An uncertain switch must wait for enumeration.");
                Call("ProcessLine", "USB accessory switch timed out. Windows did not list a new accessory.", true, usbHost);
                await Watch();
                Require(Equals(Read("recentFailure"), "usb-switch") && Get<TextBlock>("Status").Text.Contains("File transfer"),
                    "A switch failure should identify the cable and startup mode.");
                Field("retryAfter", 0L);
                await Watch();
                await Ready();
                usbHost = (System.Diagnostics.Process)Read("host")!;
                Call("ProcessLine", "Waiting for Android USB accessory permission/connection...", false, usbHost);
                Call("ProcessLine", "USB accessory ready: existing interface", false, usbHost);
                Field("firstFrameDeadline", Environment.TickCount64 - 1);
                await Watch();
                Require(Equals(Read("recentFailure"), "usb-handshake") && Get<TextBlock>("Status").Text.Contains("Unlock Android"),
                    "A missing HELLO should not be classified as a missing render.");
                Field("retryAfter", 0L);
                await Watch();
                await Ready();
                Console.WriteLine("PASS: USB enumeration and handshake failures have separate recovery instructions.");
                rate.SelectedItem = "120 FPS";
                Click("ApplyButton");
                while ((bool)Read("busy")! || !Equals(Read("activeFps"),120)) await Task.Delay(25,timeout.Token);
                Require(Equals(Read("rendered"), false) && JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(path))!
                    .Working!.Values.Single().Fps == 60, "An unrendered mode replaced the last working profile.");
                Field("firstFrameDeadline", Environment.TickCount64 - 1);
                await Watch();
                Require(Equals(Read("recentFailure"), "first-frame-timeout"), "Missing first frame did not start recovery.");
                Field("retryAfter", 0L);
                await Watch();
                await Ready();
                Require(Equals(rate.SelectedItem,"60 FPS") && Equals(Read("failures"), 0), "Recovery did not restore the confirmed mode.");
                for (int cycle = 0; cycle < 3; cycle++)
                {
                    var current = (System.Diagnostics.Process)Read("host")!;
                    using var child = System.Diagnostics.Process.GetProcessById(current.Id);
                    Click("StopButton");
                    while ((bool)Read("busy")!) await Task.Delay(25,timeout.Token);
                    await Watch();
                    Require(child.HasExited && Read("host") == null && Equals(Read("paused"), true),
                        "Disconnect left a host running or resumed without permission.");
                    Click("StartButton");
                    await Ready();
                }
                Console.WriteLine("PASS: missing first frame, last working mode recovery and three disconnect/reconnect cycles.");
                rate.SelectedItem = "30 FPS";
                Field("receiverBuild", 0);
                Call("SetConnection", Enum.Parse(typeof(MainWindow).GetNestedType("ConnectionState", BindingFlags.NonPublic)!, "Error"));
                Call("UpdateButtons");
                Require(Get<StackPanel>("UpgradeHint").Visibility == Visibility.Visible,
                    "Offer a compatible target before the Android build is known.");
                string beforeRetry = File.ReadAllText(path);
                Click("CompatibilityButton");
                while ((bool)Read("busy")! || !Equals(Read("rendered"),true)) await Task.Delay(25,timeout.Token);
                Require(Equals(Read("activeFps"),60) && Equals(Read("activeResolution"),"native") &&
                    Equals(rate.SelectedItem,"30 FPS") && File.ReadAllText(path) == beforeRetry,
                    "Temporary Native 60 retry must preserve the requested mode and saved profile.");
                Console.WriteLine("PASS: temporary Native 60 retry preserves profile and mode.");
                await (Task)typeof(MainWindow).GetMethod("StopCoreAsync",flags)!.Invoke(window,null)!;
                Field("adb",Path.Combine(root,"addi-host.exe"));
                Field("requestedSerial",null!);
                Get<ListBox>("Transport").SelectedItem = "ADB";
                Call("RestoreProfile","adb");
                Device("tablet");
                await (Task)typeof(MainWindow).GetMethod("StartHostAsync",flags)!.Invoke(window,
                    [new AndroidDevice("tablet","device","Receiver"), false])!;
                Require(File.ReadAllLines(Path.Combine(root,"adb-order.txt")).SequenceEqual(["stop","listen","reverse","start"]),
                    "The previous ADB receiver must stop before the new host can accept stale reconnects.");
                Console.WriteLine("PASS: ADB receiver shutdown precedes listener startup and reverse mapping.");
            }
            catch (Exception error) { failure = error; }
            finally
            {
                try { await (Task)typeof(MainWindow).GetMethod("StopCoreAsync",flags)!.Invoke(window,null)!; }
                finally
                {
                    Field("requestedSerial",null!);
                    Environment.SetEnvironmentVariable(Variable,null);
                    Get<Expander>("ProfilePanel").IsExpanded = false;
                    dispatcher.Continue = false;
                }
            }
        });
        Dispatcher.PushFrame(dispatcher);
        if (failure != null) throw failure;
    }
}
