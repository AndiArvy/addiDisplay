using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;

namespace AddiDisplay.Server;

public record AndroidDevice(string Serial, string State, string Model)
{
    public bool Available => State is "device" or "usb";
    public override string ToString() => Model;
}

public record UsbDevice(string Path, string Name);
public record DisplayPreferences(string? Serial, string Resolution, int Fps,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Quality = null,
    StreamQuality? ImageSettings = null);
public record SavedSettings(string? Serial = null, string Resolution = "native", int Fps = 60,
    string Transport = "usb", [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Quality = null,
    bool AllowPublicWifi = false,
    Dictionary<string, DisplayPreferences>? Profiles = null, bool NativeTouch = false, string? TouchMethod = null,
    string Theme = "dark");

public partial class MainWindow : Window
{
    private static readonly string[] Methods = ["usb", "adb", "wifi"];
    private static readonly Version MinimumAndroidVersion = new(0, 7, 2);
    private static readonly Version BundledAndroidVersion = new(0, 7, 4);
    private static readonly int[] FrameRates = [60, 90, 120];
    private static readonly ModeChoice[] AutoModes = [
        new("native", "Native", 1, 0, 0), new("half", "Half", 2, 0, 0), new("quarter", "Quarter", 4, 0, 0)
    ];
    private readonly string root = AppContext.BaseDirectory;
    private readonly string adb;
    private readonly string settingsPath = Path.Combine(SessionLog.DirectoryPath, "settings.json");
    private readonly DispatcherTimer watcher = new() { Interval = TimeSpan.FromSeconds(1) };
    private readonly Dictionary<string, DisplayPreferences> profiles;
    private string? requestedSerial;
    private SavedSettings settings = new();
    private Process? host;
    private string? activeSerial;
    private bool busy, closing, closeRequested, refreshing, usbEnabled, usbStateKnown, paused, stoppingHost, restartHost;
    private bool checkingAdb, checkingDevices;
    private int connectionRevision;
    private long retryAfter;

    public MainWindow(string[] args)
    {
        InitializeComponent();
        ImageQuality.Minimum = StreamQuality.MinPercent;
        ImageQuality.Maximum = StreamQuality.MaxPercent;
        MaxBandwidth.Minimum = StreamQuality.MinBandwidth;
        MaxBandwidth.Maximum = StreamQuality.MaxBandwidthLimit;
        string? appVersion = typeof(MainWindow).Assembly.GetName().Version?.ToString(3);
        VersionLabel.Text = $"Preview · {appVersion}";
        AboutVersion.Text = $"Personal preview · Version {appVersion}";
        adb = FindAdb();
        DashboardNav.IsChecked = true;
        Width = Math.Min(Width, SystemParameters.WorkArea.Width);
        Height = Math.Min(Height, SystemParameters.WorkArea.Height);
        RestoreWindow();
        SourceInitialized += (_, _) => UpdateTitleBar();

        try { if (File.Exists(settingsPath)) settings = JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(settingsPath)) ?? new(); }
        catch (Exception error) { SessionLog.Write("Settings: " + error.Message); }
        AppTheme.SelectedIndex = settings.Theme == "light" ? 0 : 1;
        profiles = settings.Profiles ?? new();
        if (Methods.Contains(settings.Transport))
            profiles.TryAdd(settings.Transport, new(settings.Serial, settings.Resolution, settings.Fps, settings.Quality));
        WifiPublicAccess.IsChecked = settings.AllowPublicWifi;
        TouchMethod.SelectedIndex = settings.TouchMethod switch { "hid" => 1, "windows" => 0, _ => settings.NativeTouch ? 1 : 0 };
        NativeTouch.IsChecked = settings.NativeTouch;
        TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "Off";

        string? Option(string key)
        {
            int index = Array.IndexOf(args, key);
            return index >= 0 && index + 1 < args.Length ? args[index + 1] : null;
        }
        string method = Option("--transport") ?? settings.Transport;
        if (!Methods.Contains(method)) method = "usb";
        requestedSerial = args.Contains("--auto-start") ? Option("--serial") : null;
        Transport.ItemsSource = new[] { "USB accessory", "ADB", "Wi-Fi" };
        Transport.SelectedIndex = Array.IndexOf(Methods, method);
        FrameRate.ItemsSource = FrameRates.Select(fps => $"{fps} fps").ToArray();
        RestoreProfile(method);
        var imageSettings = Option("--quality") is string quality && (IsWifi || quality != "auto")
            ? StreamQuality.FromPreset(quality, IsWifi) : SelectedQuality;
        if (int.TryParse(Option("--image-quality"), out int percent)) imageSettings = imageSettings with { Percent = percent };
        if (int.TryParse(Option("--max-bandwidth"), out int bandwidth)) imageSettings = imageSettings with { MaxBandwidth = bandwidth };
        SelectQuality(imageSettings.Normalize(IsWifi));
        if (args.Contains("--auto-start"))
        {
            if (Option("--resolution") is string resolution) SelectResolution(AutoModes, resolution);
            if (int.TryParse(Option("--fps"), out int fps) && FrameRates.Contains(fps))
                FrameRate.SelectedIndex = Array.IndexOf(FrameRates, fps);
        }
        SaveProfile();
        SyncDeviceCard();

        Loaded += async (_, _) =>
        {
            if (!File.Exists(settingsPath) && !args.Contains("--auto-start")) OpenConnectionGuide();
            watcher.Start();
            await RunConnectionAsync();
        };
        watcher.Tick += async (_, _) => await WatchConnectionAsync();
        Closing += OnClosing;
    }

    private string SelectedMethod => Methods[Math.Clamp(Transport.SelectedIndex, 0, Methods.Length - 1)];
    private bool IsUsb => SelectedMethod == "usb";
    private bool IsWifi => SelectedMethod == "wifi";
    private AndroidDevice? SelectedDevice => Devices.SelectedItem as AndroidDevice;
    private ModeChoice SelectedMode => Resolution.SelectedItem as ModeChoice ?? AutoModes[0];

    private static string FindAdb()
    {
        foreach (var process in Process.GetProcessesByName("adb"))
        {
            using (process)
            {
                try { if (process.MainModule?.FileName is string path && File.Exists(path)) return path; }
                catch { }
            }
        }
        const string existing = @"C:\Program Files\obs-studio\data\obs-plugins\droidcam-obs\adb\adb.exe";
        if (File.Exists(existing)) return existing;
        var bundled = Path.Combine(AppContext.BaseDirectory, "adb", "adb.exe");
        return File.Exists(bundled) ? bundled : "adb.exe";
    }

    private static async Task<(int Code, string Output)> RunAsync(string file, IEnumerable<string> args, int timeout = 5000)
    {
        var info = new ProcessStartInfo(file) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        foreach (var arg in args) info.ArgumentList.Add(arg);
        using var process = Process.Start(info) ?? throw new InvalidOperationException("Could not start " + Path.GetFileName(file));
        var stdout = process.StandardOutput.ReadToEndAsync();
        var stderr = process.StandardError.ReadToEndAsync();
        using var deadline = new CancellationTokenSource(timeout);
        try { await process.WaitForExitAsync(deadline.Token); }
        catch (OperationCanceledException)
        {
            try { process.Kill(); } catch (InvalidOperationException) { }
            throw new TimeoutException(Path.GetFileName(file) + " did not respond in time.");
        }
        return (process.ExitCode, (await stdout) + "\n" + (await stderr));
    }

    private async Task<string> Adb(string serial, string[] args, int timeout = 5000)
    {
        var result = await RunAsync(adb, new[] { "-s", serial }.Concat(args), timeout);
        if (result.Code != 0 || (args is ["shell", "am", "start", ..] && result.Output.Contains("Error:")))
            throw new InvalidOperationException(result.Output.Trim());
        return result.Output;
    }

    private static async Task<bool> IsUsbDriverInstalledAsync()
    {
        var result = await RunAsync("pnputil.exe", ["/enum-drivers", "/class", "USBDevice"]);
        if (result.Code != 0) throw new InvalidOperationException(result.Output.Trim());
        return result.Output.Contains("AddiUsb.inf", StringComparison.OrdinalIgnoreCase);
    }

    private async Task RefreshUsbStateAsync()
    {
        connectionRevision++;
        try
        {
            usbEnabled = await IsUsbDriverInstalledAsync();
            usbStateKnown = true;
        }
        catch (Exception error)
        {
            usbStateKnown = false;
            DiagnosticDetail.Text = error.Message;
            SessionLog.Write("USB state: " + error.Message);
        }
    }

    private void SelectResolution(IEnumerable<ModeChoice> modes, string key)
    {
        Resolution.ItemsSource = modes;
        Resolution.SelectedItem = Resolution.Items.Cast<ModeChoice>().FirstOrDefault(mode => mode.Key == key) ?? Resolution.Items[0];
    }

    private void RestoreProfile(string method)
    {
        bool wifi = method == "wifi";
        var profile = profiles.GetValueOrDefault(method) ?? new(null, "native", 60, wifi ? "auto" : null);
        refreshing = true;
        Devices.ItemsSource = null;
        SelectResolution(AutoModes, profile.Resolution);
        FrameRate.SelectedIndex = Math.Max(0, Array.IndexOf(FrameRates, profile.Fps));
        SelectQuality((profile.ImageSettings ?? StreamQuality.FromPreset(profile.Quality, wifi)).Normalize(wifi));
        refreshing = false;
    }

    private void SelectQuality(StreamQuality quality)
    {
        ImageQuality.Value = quality.Percent;
        MaxBandwidth.Value = quality.MaxBandwidth;
        AdaptiveQuality.IsChecked = quality.Adaptive;
    }

    private void SaveProfile()
    {
        string method = SelectedMethod;
        string? serial = SelectedDevice?.Serial ?? profiles.GetValueOrDefault(method)?.Serial;
        profiles[method] = new(serial, SelectedMode.Key, SelectedFps, ImageSettings: SelectedQuality);
        settings = settings with { Serial = serial, Resolution = SelectedMode.Key, Fps = SelectedFps,
            Transport = method, Quality = null, Profiles = profiles };
    }

    private async void TransportChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!IsLoaded || busy || Transport.SelectedIndex < 0) return;
        requestedSerial = null;
        paused = false;
        RestoreProfile(SelectedMethod);
        SaveProfile();
        SaveSettings();
        SyncDeviceCard();
        await RunConnectionAsync(replace: true);
    }

    private async Task WatchConnectionAsync()
    {
        if (closeRequested)
        {
            if (!busy) Close();
            return;
        }
        if (busy || paused) return;
        if (!IsHostRunning || restartHost)
        {
            if (Environment.TickCount64 < retryAfter) return;
            if (IsWifi || host != null || restartHost) await RunConnectionAsync();
            else await WatchWiredDevicesAsync();
        }
        else if (!IsUsb && !IsWifi) await CheckAdbDeviceAsync();
    }

    private async Task WatchWiredDevicesAsync()
    {
        if (checkingDevices || (IsUsb && usbStateKnown && !usbEnabled)) return;
        string method = SelectedMethod;
        int revision = connectionRevision;
        bool ScanIsCurrent() => !busy && !paused && !closeRequested && host == null &&
            revision == connectionRevision && method == SelectedMethod;
        checkingDevices = true;
        try
        {
            if (IsUsb && !usbStateKnown)
            {
                bool installed = await Task.Run(IsUsbDriverInstalledAsync);
                if (!ScanIsCurrent()) return;
                usbStateKnown = true;
                usbEnabled = installed;
                if (!installed) { ShowUsbSetup(); UpdateButtons(); return; }
                UpdateButtons();
            }

            var devices = await Task.Run(() => ReadDevicesAsync(method));
            if (!ScanIsCurrent()) return;
            ApplyDeviceSnapshot(devices);
            if (SelectedDevice is { Available: true }) await RunConnectionAsync(devicesScanned: true);
            else ShowWaitingForDevice();
        }
        catch (Exception error)
        {
            if (ScanIsCurrent()) ReportConnectionFailure(error);
        }
        finally { checkingDevices = false; }
    }

    private string HostExecutable()
    {
        string path = Path.Combine(root, "addi-host.exe");
        if (!File.Exists(path)) throw new FileNotFoundException("Extract the complete addiDisplay package to get the Windows host.");
        return path;
    }

    private async Task<List<AndroidDevice>> ReadDevicesAsync(string method)
    {
        bool usb = method == "usb";
        var result = usb
            ? await RunAsync(HostExecutable(), ["--usb-list"])
            : await RunAsync(adb, ["devices", "-l"]);
        if (result.Code != 0) throw new InvalidOperationException(result.Output.Trim());
        List<AndroidDevice> devices = usb
            ? (JsonSerializer.Deserialize<List<UsbDevice>>(result.Output.Trim()) ?? []).Select(device => new AndroidDevice(device.Path, "usb", device.Name)).ToList()
            : ParseAdbDevices(result.Output);
        if (usb && devices.Count > 1)
            devices = devices.OrderBy(device => device.Serial, StringComparer.OrdinalIgnoreCase)
                .Select((device, index) => device with { Model = $"USB device {index + 1}" }).ToList();
        return devices;
    }

    private void ApplyDeviceSnapshot(List<AndroidDevice> devices)
    {
        string? wanted = SelectedDevice?.Serial ?? profiles.GetValueOrDefault(SelectedMethod)?.Serial;
        var preferred = devices.FirstOrDefault(device => string.Equals(device.Serial, requestedSerial ?? wanted, StringComparison.OrdinalIgnoreCase));
        var available = devices.Where(device => device.Available).ToArray();

        // Select automatically only when there is one usable device or a saved choice.
        // An explicit command-line serial never falls back to another device.
        var selected = requestedSerial != null ? preferred
            : preferred is { Available: true } ? preferred
            : available.Length == 1 ? available[0]
            : preferred ?? (devices.Count == 1 ? devices[0] : null);
        bool listChanged = !Devices.Items.Cast<AndroidDevice>().SequenceEqual(devices);
        if (!listChanged && Equals(SelectedDevice, selected)) return;
        refreshing = true;
        if (listChanged) Devices.ItemsSource = devices;
        Devices.SelectedItem = selected;
        refreshing = false;
        SyncDeviceCard();
    }

    private async Task CheckAdbDeviceAsync()
    {
        if (busy || checkingAdb || activeSerial is not string serial) return;
        var owner = host;
        checkingAdb = true;
        bool lost = false;
        try
        {
            var result = await Task.Run(() => RunAsync(adb, ["devices", "-l"], 2000));
            lost = result.Code == 0 && !ParseAdbDevices(result.Output).Any(device => device.Serial == serial && device.Available);
        }
        catch (Exception error) { SessionLog.Write("ADB discovery: " + error.Message); }
        finally { checkingAdb = false; }
        if (lost && host == owner && !paused && !IsUsb && !IsWifi) await RunConnectionAsync(replace: true);
    }

    private static List<AndroidDevice> ParseAdbDevices(string output)
    {
        var devices = new List<AndroidDevice>();
        foreach (string line in output.Split('\n'))
        {
            var match = Regex.Match(line, @"^(\S+)\s+(device|unauthorized|offline)\b(.*)$");
            if (!match.Success) continue;
            string model = Regex.Match(match.Groups[3].Value, @"model:(\S+)").Groups[1].Value.Replace('_', ' ');
            devices.Add(new(match.Groups[1].Value, match.Groups[2].Value, string.IsNullOrEmpty(model) ? "Android device" : model));
        }
        return devices;
    }

    private async void DeviceChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!IsLoaded || refreshing || busy) return;
        requestedSerial = null;
        refreshing = true;
        SelectResolution(AutoModes, SelectedMode.Key);
        refreshing = false;
        SyncDeviceCard();
        if (paused) { SaveProfile(); SaveSettings(); }
        else await RunConnectionAsync(replace: true);
    }

    private async void Refresh_Click(object sender, RoutedEventArgs e)
    {
        if (busy || paused || IsHostRunning) return;
        if (IsUsb) usbStateKnown = false;
        await RunConnectionAsync();
    }

    private async void Start_Click(object sender, RoutedEventArgs e)
    {
        paused = false;
        await RunConnectionAsync(replace: true);
    }

    private async void Stop_Click(object sender, RoutedEventArgs e)
    {
        paused = true;
        await RunConnectionAsync();
    }

    private async Task RunConnectionAsync(bool replace = false, bool devicesScanned = false)
    {
        if (busy || closeRequested) return;
        connectionRevision++;
        retryAfter = 0;
        busy = true;
        UpdateButtons();
        try
        {
            if (paused || replace || restartHost || host is { HasExited: true })
                await StopCoreAsync();
            if (paused)
            {
                SetConnection(ConnectionState.Paused);
                Status.Text = "Connection paused. Resume or choose another method.";
                if (IsWifi) WifiStatus.Text = "Server paused";
                return;
            }

            if (IsUsb && !usbStateKnown) await RefreshUsbStateAsync();
            if (IsUsb && (!usbStateKnown || !usbEnabled))
            {
                ShowUsbSetup();
                return;
            }
            if (!IsWifi && !IsHostRunning && !devicesScanned)
                ApplyDeviceSnapshot(await ReadDevicesAsync(SelectedMethod));
            if (IsHostRunning) return;
            if (!IsWifi && SelectedDevice is not { Available: true })
            {
                ShowWaitingForDevice();
                return;
            }

            SaveProfile();
            SaveSettings();
            await StartHostAsync(SelectedDevice);
        }
        catch (Exception error)
        {
            try { await StopCoreAsync(); }
            catch (Exception cleanup) { SessionLog.Write("Cleanup: " + cleanup.Message); restartHost = true; }
            ReportConnectionFailure(error);
        }
        finally
        {
            busy = false;
            UpdateButtons();
        }
    }

    private void ShowUsbSetup()
    {
        SetConnection(usbStateKnown ? ConnectionState.Detected : ConnectionState.Error);
        Status.Text = usbStateKnown ? "Enable USB accessory once, then plug in your Android device." : "Could not check the USB driver. Open Diagnostics.";
        retryAfter = Environment.TickCount64 + 5000;
    }

    private void ShowWaitingForDevice()
    {
        var state = SelectedDevice == null ? ConnectionState.Waiting : ConnectionState.Detected;
        if (connectionState != state)
        {
            SetConnection(state);
            UpdateButtons();
        }
        ShowWiredStatus();
    }

    private void ReportConnectionFailure(Exception error)
    {
        SetConnection(ConnectionState.Error);
        DiagnosticDetail.Text = error.Message;
        Status.Text = IsWifi ? "Wi-Fi could not start. Open Diagnostics for details."
            : IsUsb ? "USB accessory could not connect. Check the cable or open Diagnostics."
            : "ADB could not connect. Check USB debugging or open Diagnostics.";
        SessionLog.Write($"Connection ({SelectedMethod}): {error.Message}");
        retryAfter = Environment.TickCount64 + 5000;
        UpdateButtons();
    }

    private async Task StartHostAsync(AndroidDevice? device)
    {
        string hostPath = HostExecutable();
        string apk = Path.Combine(root, "addiDisplay.apk");
        var mode = SelectedMode;
        int fps = SelectedFps;
        var quality = SelectedQuality;
        string? serial = SelectedMethod == "adb" ? device?.Serial : null;
        SetConnection(ConnectionState.Connecting);
        TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "Off";
        Status.Text = IsWifi ? "Starting the encrypted Wi-Fi server…" : "Connecting to your Android device…";
        if (serial != null)
        {
            var package = await Adb(serial, ["shell", "dumpsys", "package", "dev.addidisplay"]);
            var version = Regex.Match(package, @"(?m)^\s*versionName=(\S+)");
            bool bundled = File.Exists(apk);
            if (!Version.TryParse(version.Groups[1].Value, out var installedVersion)
                || installedVersion < (bundled ? BundledAndroidVersion : MinimumAndroidVersion))
            {
                if (!bundled) throw new FileNotFoundException("Extract the complete addiDisplay package to get its Android APK.");
                Status.Text = "Installing addiDisplay on Android…";
                try { await Adb(serial, ["install", "-r", apk], 30000); }
                catch (Exception error) when (installedVersion != null && installedVersion >= MinimumAndroidVersion)
                {
                    SessionLog.Write("ADB app update could not be installed; continuing with the compatible Android app. " + error.Message);
                }
            }
        }

        string token = Convert.ToHexString(RandomNumberGenerator.GetBytes(16)).ToLowerInvariant();
        var info = new ProcessStartInfo(hostPath) { WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true };
        List<string> args = ["--token", token, "--image-quality", quality.Percent.ToString(CultureInfo.InvariantCulture),
            "--max-bandwidth", quality.MaxBandwidth.ToString(CultureInfo.InvariantCulture)];
        if (quality.Adaptive) args.AddRange(["--quality", "auto"]);
        if (IsUsb) args.AddRange(["--usb", "--usb-path", device!.Serial, "--resolution", mode.Key, "--fps", fps.ToString(), "--usb-auto"]);
        if (IsWifi) args.AddRange(["--port", "0", "--control"]);
        if (settings.NativeTouch) args.Add(TouchMethod.SelectedIndex == 1 ? "--touch" : "--software-touch");
        foreach (var arg in args) info.ArgumentList.Add(arg);

        var ready = new TaskCompletionSource<int>(TaskCreationOptions.RunContinuationsAsynchronously);
        var running = new Process { StartInfo = info, EnableRaisingEvents = true };
        running.OutputDataReceived += (_, e) =>
        {
            if (e.Data == null) return;
            SessionLog.Write(e.Data);
            if (e.Data.StartsWith("Listening"))
            {
                var port = Regex.Match(e.Data, @"loopback:(\d+)");
                ready.TrySetResult(port.Success ? int.Parse(port.Groups[1].Value) : 0);
            }
            Dispatcher.BeginInvoke(() => ProcessLine(e.Data, false, running));
        };
        running.ErrorDataReceived += (_, e) =>
        {
            if (e.Data == null) return;
            SessionLog.Write(e.Data);
            Dispatcher.BeginInvoke(() => ProcessLine(e.Data, true, running));
        };
        running.Exited += (_, _) => ready.TrySetException(new InvalidOperationException("The Windows host exited during startup. See the session log."));
        try { if (!running.Start()) throw new InvalidOperationException("Could not start the Windows host."); }
        catch { running.Dispose(); throw; }
        host = running;
        activeResolution = mode.Key;
        activeFps = fps;
        activeDevice = device?.Serial;
        activeImageSettings = quality;
        running.BeginOutputReadLine();
        running.BeginErrorReadLine();

        int localPort = await ready.Task.WaitAsync(TimeSpan.FromSeconds(5));
        if (IsWifi)
        {
            RefreshWifiAddresses();
            wifiIdentity ??= WifiIdentity.LoadOrCreate(SessionLog.DirectoryPath);
            wifi = new WifiServer(wifiIdentity, localPort, token, mode.Divisor, fps, (state, name) => WifiEvent(running, state, name));
            DeviceName.Text = "Wi-Fi";
            ShowWifiWaiting();
            SessionLog.Write("Wi-Fi server started (TLS, local-network discovery)");
        }
        else if (serial != null)
        {
            await Adb(serial, ["reverse", "tcp:27183", "tcp:27183"]);
            activeSerial = serial;
            await Adb(serial, ["shell", "input", "keyevent", "KEYCODE_WAKEUP"]);
            await Adb(serial, ["shell", "am", "force-stop", "dev.addidisplay"]);
            await Adb(serial, ["shell", "am", "start", "-n", "dev.addidisplay/.MainActivity",
                "--es", "token", token, "--es", "resolution", mode.Key, "--ei", "fps", fps.ToString()]);
            if (connectionState == ConnectionState.Connecting) Status.Text = "Unlock your Android device to show the display.";
        }
        else if (connectionState == ConnectionState.Connecting)
        {
            Status.Text = "Allow the USB accessory prompt on Android if it appears.";
        }
    }

    private void ProcessLine(string line, bool error, Process owner)
    {
        if (host != owner || stoppingHost) return;
        if (line.StartsWith("Touch: "))
        {
            TouchState.Text = line[7..];
            return;
        }
        if (error)
        {
            ResetMetrics();
            DiagnosticDetail.Text = line.Replace("Session: ", "");
            Status.Text = IsWifi ? "Wi-Fi stream interrupted. The server is ready for a reconnect."
                : "Connection interrupted. Open addiDisplay on Android or reconnect the cable.";
            SetConnection(ConnectionState.Error);
            UpdateButtons();
            return;
        }
        if (line.StartsWith("Waiting for Android USB accessory"))
        {
            ResetMetrics();
            SetConnection(ConnectionState.Connecting);
            Status.Text = "Open addiDisplay on Android and allow the USB accessory prompt if it appears.";
        }
        if (line.StartsWith("Encoder: "))
        {
            var encoding = Regex.Match(line, @"quality=(\w+) bitrate_mbps=(\d+)");
            var backend = Regex.Match(line, @"backend=(NVENC|Intel|AMD)\b");
            if (encoding.Success)
            {
                encoderBackend = backend.Success ? backend.Groups[1].Value : null;
                adaptiveEncoding = encoding.Groups[1].Value == "auto";
                ShowEncodingDetail(int.Parse(encoding.Groups[2].Value, CultureInfo.InvariantCulture));
            }
        }
        if (IsWifi && line.StartsWith("Wi-Fi quality: "))
        {
            WifiQualityStatus.Text = line.EndsWith("feedback unavailable")
                ? "Update the Android app to enable automatic quality and Android FPS."
                : "This graphics driver is keeping the current bitrate for this session.";
        }
        if (IsWifi && line.StartsWith("Wi-Fi metrics: "))
        {
            var feedback = Regex.Match(line, @"rendered_millifps=(\d+) bitrate_mbps=(\d+)");
            if (feedback.Success)
            {
                AndroidRenderFps.Text = (double.Parse(feedback.Groups[1].Value, CultureInfo.InvariantCulture) / 1000).ToString("F1");
                ShowEncodingDetail(int.Parse(feedback.Groups[2].Value, CultureInfo.InvariantCulture));
            }
        }
        var dimensions = Regex.Match(line, @"Device: native_width=(\d+) native_height=(\d+)");
        if (dimensions.Success)
        {
            refreshing = true;
            SelectResolution(ModeChoice.ForSize(int.Parse(dimensions.Groups[1].Value), int.Parse(dimensions.Groups[2].Value)), SelectedMode.Key);
            refreshing = false;
            DeviceDetail.Text = $"{dimensions.Groups[1].Value} × {dimensions.Groups[2].Value} native";
        }
        if (line.StartsWith("Connected: "))
        {
            var target = Regex.Match(line, @"Connected: (\d+)x(\d+) @ (\d+) HEVC");
            if (target.Success)
            {
                var mode = Resolution.Items.Cast<ModeChoice>().FirstOrDefault(value => value.Width == int.Parse(target.Groups[1].Value) && value.Height == int.Parse(target.Groups[2].Value));
                int fps = int.Parse(target.Groups[3].Value);
                bool pending = HasChanges;
                activeResolution = mode?.Key ?? activeResolution;
                activeFps = fps;
                if (!pending)
                {
                    refreshing = true;
                    if (mode != null) Resolution.SelectedItem = mode;
                    FrameRate.SelectedIndex = Array.IndexOf(FrameRates, fps);
                    refreshing = false;
                    SaveProfile();
                    SaveSettings();
                }
            }
            restartHost = false;
            SetConnection(ConnectionState.Streaming);
            ActiveTarget.Text = line[11..].Replace(" HEVC", "");
            Status.Text = "Your Android device is an extended Windows display. Drag a window onto it.";
            TargetFps.Text = activeFps.ToString();
        }
        var sent = Regex.Match(line, @"\brecent_fps=([\d.]+)");
        if (!sent.Success) sent = Regex.Match(line, @"\bavg_fps=([\d.]+)");
        if (sent.Success && double.TryParse(sent.Groups[1].Value, CultureInfo.InvariantCulture, out double valueSent))
            ActualFps.Text = $"{valueSent:F1}";
        var capture = Regex.Match(line, @"\brecent_capture_fps=([\d.]+)");
        if (!capture.Success) capture = Regex.Match(line, @"\bcaptured_fps=([\d.]+)");
        if (capture.Success && double.TryParse(capture.Groups[1].Value, CultureInfo.InvariantCulture, out double valueCapture))
            CapturedFps.Text = $"{valueCapture:F1}";
        UpdateButtons();
    }

    private async Task StopCoreAsync()
    {
        HidePairing();
        stoppingHost = true;
        try
        {
            if (wifi != null)
            {
                var server = wifi;
                wifi = null;
                await server.DisposeAsync();
            }
            if (host is Process running)
            {
                if (!running.HasExited)
                {
                    if (EventWaitHandle.TryOpenExisting($"Local\\addiDisplayStop-{running.Id}", out var signal))
                    {
                        using (signal) signal.Set();
                    }
                    await running.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(12));
                }
                host = null;
                running.Dispose();
            }
            if (activeSerial is string serial)
            {
                activeSerial = null;
                try { await Adb(serial, ["reverse", "--remove", "tcp:27183"], 2000); }
                catch (Exception error) { SessionLog.Write("ADB cleanup: " + error.Message); }
            }
            ResetMetrics();
            TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "Off";
            restartHost = false;
        }
        finally { stoppingHost = false; }
    }

    private async void InstallDriver_Click(object sender, RoutedEventArgs e) => await InstallDisplayAsync();

    private async Task InstallDisplayAsync()
    {
        if (busy) return;
        bool installed = await RunSetupAsync("Installing the Windows display driver…", "install-display.ps1",
            $" -PackageDirectory \"{Path.Combine(root, "driver")}\"");
        if (installed) await RunConnectionAsync();
    }

    private async void NativeTouchChanged(object sender, RoutedEventArgs e)
    {
        if (!IsLoaded || busy) return;
        bool wasEnabled = settings.NativeTouch;
        settings = settings with { NativeTouch = NativeTouch.IsChecked == true, TouchMethod = TouchMethod.SelectedIndex == 1 ? "hid" : "windows" };
        SaveSettings();
        TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "Off";
        UpdateButtons();
        if ((wasEnabled || settings.NativeTouch) && IsHostRunning && !paused) await RunConnectionAsync(replace: true);
    }

    private async void InstallTouch_Click(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        bool installed = await RunSetupAsync("Installing the native touch driver…", "install-touch.ps1",
            $" -PackageDirectory \"{Path.Combine(root, "touch-driver")}\"");
        TouchState.Text = installed ? "Driver installed. Enable native touch and start addiDisplay as administrator."
            : DiagnosticDetail.Text;
        if (installed) await RunConnectionAsync();
    }

    private async void UsbServer_Click(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        if (!usbStateKnown)
        {
            busy = true;
            UpdateButtons();
            try { await RefreshUsbStateAsync(); }
            finally { busy = false; UpdateButtons(); }
            return;
        }
        await ChangeUsbServiceAsync(!usbEnabled);
    }

    private async void UsbEnable_Click(object sender, RoutedEventArgs e) => await ChangeUsbServiceAsync(true);
    private async void UsbRepair_Click(object sender, RoutedEventArgs e) => await ChangeUsbServiceAsync(true);

    private async Task ChangeUsbServiceAsync(bool enable)
    {
        if (busy) return;
        bool installed = await RunSetupAsync(enable ? "Enabling the Windows USB accessory driver…" : "Restoring the Windows file-transfer driver…",
            enable ? "install-usb.ps1" : "uninstall-usb.ps1",
            enable ? $" -PackageDirectory \"{Path.Combine(root, "usb-driver")}\"" : "");
        busy = true;
        UpdateButtons();
        try { await RefreshUsbStateAsync(); }
        finally { busy = false; UpdateButtons(); }
        if (installed && usbStateKnown && usbEnabled != enable)
        {
            DiagnosticDetail.Text = "Windows has not finished changing the USB driver. Reconnect the Android device.";
            SetConnection(ConnectionState.Error);
        }
        UpdateButtons();
        if (installed) await RunConnectionAsync();
    }

    private async Task<bool> RunSetupAsync(string message, string script, string extra)
    {
        connectionRevision++;
        busy = true;
        UpdateButtons();
        try
        {
            await StopCoreAsync();
            Status.Text = message;
            var start = new ProcessStartInfo("powershell.exe") { UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden,
                Arguments = $"-NoProfile -ExecutionPolicy Bypass -File \"{Path.Combine(root, "tools", script)}\"{extra} -ReportDirectory \"{SessionLog.DirectoryPath}\"" };
            using var install = Process.Start(start) ?? throw new InvalidOperationException("Installer did not start.");
            await install.WaitForExitAsync();
            if (script == "install-touch.ps1" && install.ExitCode == 52)
                throw new InvalidOperationException("Windows blocked the native touch driver signature (Code 52). See the touch test guide.");
            if (install.ExitCode != 0) throw new InvalidOperationException("Windows setup failed. Open the session logs for details.");
            return true;
        }
        catch (Exception error)
        {
            SetConnection(ConnectionState.Error);
            Status.Text = "Windows setup did not finish. Open Diagnostics for details.";
            DiagnosticDetail.Text = error.Message;
            SessionLog.Write("Setup: " + error.Message);
            retryAfter = Environment.TickCount64 + 5000;
            return false;
        }
        finally { busy = false; UpdateButtons(); }
    }

    private void Logs_Click(object sender, RoutedEventArgs e)
    {
        Directory.CreateDirectory(SessionLog.DirectoryPath);
        Process.Start(new ProcessStartInfo("explorer.exe", SessionLog.DirectoryPath) { UseShellExecute = true });
    }

    private async void OnClosing(object? sender, CancelEventArgs e)
    {
        if (closing) return;
        e.Cancel = true;
        closeRequested = true;
        if (busy) return;
        busy = true;
        UpdateButtons();
        try
        {
            await StopCoreAsync();
            watcher.Stop();
            SaveWindow();
            wifiIdentity?.Dispose();
            closing = true;
            _ = Dispatcher.BeginInvoke(Close);
        }
        catch (Exception error)
        {
            SessionLog.Write("Closing: " + error.Message);
            Status.Text = "Could not stop the connection. Open Diagnostics for details.";
            closeRequested = false;
            busy = false;
            UpdateButtons();
        }
    }
}
