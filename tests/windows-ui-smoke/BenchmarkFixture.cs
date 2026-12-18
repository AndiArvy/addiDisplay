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
            Console.WriteLine("""[{"Path":"mock","Name":"Receiver","Accessory":true,"Serial":"tablet"}]""");
            return 0;
        }
        if (!args.Contains("--usb") || !args.Contains("mock")) return 2;
        using var stop = new EventWaitHandle(false, EventResetMode.ManualReset, $"Local\\addiDisplayStop-{Environment.ProcessId}");
        string Option(string key) => args[Array.IndexOf(args, key) + 1];
        var width = Option("--resolution") == "native" ? 2560 : 1280;
        var rate = int.Parse(Option("--fps"));
        var preset = Option("--latency") == "adaptive" ? 3 : 0;
        var encoder = Option("--encoder") == "nvenc-p1" ? "P1" : "P3";
        Console.WriteLine("Listening on native USB accessory");
        Console.WriteLine("Device: native_width=2560 native_height=1600 temporary_modes=1");
        Console.WriteLine($"Connected: {width}x{width * 5 / 8} @ {rate} HEVC");
        Console.WriteLine($"Encoder: backend=NVENC preset={encoder} quality=custom bitrate_mbps=24");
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
        Get<ListBox>("Transport").SelectedIndex = 1;
        Call("RestoreProfile","adb");
        Device("tablet");
        rate.SelectedIndex = 2;
        Call("SaveProfile");
        Device("phone");
        Require(rate.SelectedIndex == 0, "New device inherited a previous device's rate.");
        rate.SelectedIndex = 1;
        Call("SaveProfile");
        Device("tablet");
        Require(rate.SelectedIndex == 2, "The returning tablet lost its settings.");
        Get<ListBox>("Transport").SelectedIndex = 0;
        Call("RestoreProfile","usb");
        Require(rate.SelectedIndex == 0,"USB inherited the ADB profile.");
        Get<Expander>("ProfilePanel").IsExpanded = true;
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
                Click("BenchmarkButton");
                Click("CancelBenchmark");
                await Ready();
                Require(Get<TextBlock>("BenchmarkStatus").Text.Contains("canceled") && rate.SelectedIndex == 0,
                    "Cancel must return to the original mode.");
                Click("BenchmarkButton");
                await Ready();
                var settings = JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(path))!;
                var report = settings.Benchmarks?.Values.SingleOrDefault();
                Require(report?.Results.Length == 4 && report.Best?.Mode.Fps == 90 &&
                    report.Results.All(r => r.Rendered == r.Mode.Fps), "Reject high p99 and ignore startup windows. " + Get<TextBlock>("BenchmarkStatus").Text);
                Require((report! with { Results = report.Results.Where(r => r.Mode.Fps == 120).ToArray() }).Best == null,
                    "An unstable result must not produce a recommendation.");
                Require(settings.Fps == 60 && rate.SelectedIndex == 0, "Benchmark persisted a temporary mode.");
                name.Text = "Desk";
                Click("SaveNamed");
                capture("benchmark", 1060, 1120, 1);
                capture("benchmark-compact", 640, 1100, 1);
                Click("ApplyBenchmark");
                await Ready();
                Require(rate.SelectedIndex == 1,"Apply should select 90 FPS.");
                Click("UndoProfile");
                await Ready();
                Require(rate.SelectedIndex == 0,"Undo should restore 60 FPS.");
                rate.SelectedIndex = 2;
                name.Text = "Desk";
                Click("LoadNamed");
                Require(rate.SelectedIndex == 0 && Get<TextBlock>("BenchmarkSummary").Text.Contains("90 FPS"),
                    "Named profile lost the saved recommendation.");
                Click("RemoveNamed");
                Require(name.Items.Count == 0,"Deleting a named profile failed.");
                Console.WriteLine("PASS: device isolation, cancel, benchmark sampling, scoring, persistence, apply and revert.");
            }
            catch (Exception error) { failure = error; }
            finally
            {
                try { await (Task)typeof(MainWindow).GetMethod("StopCoreAsync",flags)!.Invoke(window,null)!; }
                finally
                {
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
