using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Reflection;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Threading;

namespace AddiDisplay.Server;

public record AndroidDevice(string Serial, string State, string Model)
{
    public bool Available => State is "device" or "usb";
    internal string? UsbSerial { get; init; }
    internal string? SelectionLabel { get; init; }
    public override string ToString() => SelectionLabel ?? Model;
}

public record UsbDevice(string Path, string Name, bool Accessory = false, string? Serial = null);
public record DisplayPreferences(string? Serial, string Resolution, int Fps,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Quality = null,
    StreamQuality? ImageSettings = null,
    [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Encoder = null,
    string Latency = "balanced", bool Eco = false, string Preset = "Custom", string Placement = "right");
public record SavedSettings(string? Serial = null, string Resolution = "native", int Fps = 60,
    string Transport = "usb", [property: JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] string? Quality = null,
    bool AllowPublicWifi = false,
    Dictionary<string, DisplayPreferences>? Profiles = null, bool NativeTouch = false, string? TouchMethod = null,
    string Theme = "dark", Dictionary<string, BenchmarkReport>? Benchmarks = null,
    Dictionary<string, DisplayPreferences>? Working = null, bool AutoTray = false, bool SetupComplete = false,
    int Schema = 0)
{
    internal bool UsesPointer => TouchMethod is "pointer" or "hid" || (TouchMethod == null && NativeTouch);
}

public partial class MainWindow : Window
{
    private static readonly (string Id, string Label)[] ConnectionMethods =
        [("usb", "USB accessory"), ("wifi", "Wi-Fi"), ("adb", "ADB")];
    private static readonly string[] Methods = ConnectionMethods.Select(method => method.Id).ToArray();
    private const int MinimumAndroidVersionCode = 9;
    internal const int BundledAndroidVersionCode = 24;
    internal const string BundledAndroidVersion = "0.8.1";
    private static readonly int[] FrameRates = ModeChoice.Rates;
    private int[] availableRates = FrameRates;
    private static readonly ModeChoice[] AutoModes = ModeChoice.ForSize(0,0).ToArray();
    private int receiverModeId, receiverRateMask;
    private bool automaticRate, negotiatedAuto;
    private void SelectRate(int requested) {
        availableRates = ModeChoice.AvailableRates(receiverMaxFps, receiverRateMask);
        if (displayDriver.Package is Version installed && installed < new Version(0,2,1,0))
            availableRates = availableRates.Where(rate => rate != 72 && rate <= 120).ToArray();
        FrameRate.ItemsSource = availableRates.Select(rate => rate == 0 ? "Auto" : $"{rate} FPS").ToArray();
        FrameRate.SelectedIndex = Array.FindLastIndex(availableRates, rate => rate <= Math.Max(0,requested));
    }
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
        QuickPreset.ItemsSource = Presets;
        Placement.ItemsSource = new[] { "Right", "Left", "Above", "Below" };
        QualityMode.ItemsSource = new[] { "Auto", "Low Bandwidth", "Balanced", "High", "Maximum", "Custom" };
        string? appVersion = typeof(MainWindow).Assembly.GetName().Version?.ToString(3);
        VersionLabel.Text = $"v{appVersion}";
        var build = typeof(MainWindow).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?
            .InformationalVersion.Split('+')[0];
        AboutVersion.Text = $"Version {build ?? appVersion}";
        adb = FindAdb();
        DashboardNav.IsChecked = true;
        Width = Math.Min(Width, SystemParameters.WorkArea.Width);
        Height = Math.Min(Height, SystemParameters.WorkArea.Height);
        RestoreWindow();
        SourceInitialized += (_, _) => InitializeTitleBar();
        InitializeTray();

        try { if (File.Exists(settingsPath)) settings = JsonSerializer.Deserialize<SavedSettings>(File.ReadAllText(settingsPath)) ?? new(); }
        catch (Exception error) { SessionLog.Write("Settings: " + error.Message); }
        SetTheme(settings.Theme);
        profiles = settings.Profiles ?? new();
        AutoTray.IsChecked = settings.AutoTray;
        ReadStartup();
        if (settings.Schema == 0 && File.Exists(settingsPath) && Methods.Contains(settings.Transport))
            profiles.TryAdd(settings.Transport, new(settings.Serial, settings.Resolution, settings.Fps, settings.Quality));
        WifiPublicAccess.IsChecked = settings.AllowPublicWifi;
        TouchMethod.SelectedIndex = settings.UsesPointer ? 1 : 0;
        NativeTouch.IsChecked = settings.NativeTouch;
        TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "";
        pairingCredentialsSaved = File.Exists(WifiIdentity.StoragePath(SessionLog.DirectoryPath));

        string? Option(string key)
        {
            int index = Array.IndexOf(args, key);
            return index >= 0 && index + 1 < args.Length ? args[index + 1] : null;
        }
        string method = Option("--transport") ?? settings.Transport;
        if (!Methods.Contains(method)) method = "usb";
        requestedSerial = args.Contains("--auto-start") ? Option("--serial") : null;
        Transport.ItemsSource = GuideMethod.ItemsSource = ConnectionMethods.Select(method => method.Label).ToArray();
        GuideResults.ItemsSource = guideChecks;
        Transport.SelectedIndex = Array.IndexOf(Methods, method);
        EncoderMethod.ItemsSource = EncoderOptions;
        LatencyMethod.ItemsSource = LatencyOptions;
        RestoreProfile(method);
        void ApplyOptions()
        {
            var imageSettings = Option("--quality") is string quality
                ? quality == "auto" && !IsWifi ? StreamQuality.Automatic : StreamQuality.FromPreset(quality, IsWifi)
                : SelectedQuality;
            if (int.TryParse(Option("--image-quality"), out int percent)) imageSettings = imageSettings with { Percent = percent, Mode = "legacy" };
            if (int.TryParse(Option("--max-bandwidth"), out int bandwidth)) imageSettings = imageSettings with { MaxBandwidth = bandwidth };
            SelectQuality(imageSettings.Normalize(IsWifi));
            if (!args.Contains("--auto-start")) return;
            if (Option("--resolution") is string resolution) SelectResolution(AutoModes, resolution);
            if (int.TryParse(Option("--fps"), out int fps) && FrameRates.Contains(fps))
                SelectRate(fps);
        }
        SaveProfile();
        ApplyOptions();
        if (!IsWifi && args.Length > 0) firstDeviceOptions = ApplyOptions;
        SyncDeviceCard();
        SetConnection(ConnectionState.Waiting);

        Loaded += StartWindow;
        async void StartWindow(object sender, RoutedEventArgs e)
        {
            Loaded -= StartWindow;
            if (args.Contains("--setup"))
            {
                paused = true;
                SettingsNav.IsChecked = true;
            }
            else if (!settings.SetupComplete && !args.Contains("--auto-start"))
            {
                GuideMethod.SelectedIndex = Transport.SelectedIndex;
                await RunGuideAsync();
            }
            watcher.Start();
            await RunConnectionAsync();
        }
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
        int revision = ++connectionRevision;
        try
        {
            bool installed = await IsUsbDriverInstalledAsync();
            if (revision != connectionRevision) return;
            usbEnabled = installed;
            usbStateKnown = true;
        }
        catch (Exception error)
        {
            if (revision != connectionRevision) return;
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
        var profile = TransportDefault(method);
        refreshing = true;
        Devices.ItemsSource = null;
        refreshing = false;
        automaticKey = null;
        firstDeviceOptions = null;
        ResetProfileTools();
        ShowPreferences(profile, wifi, true);
    }

    private void ShowPreferences(DisplayPreferences profile, bool wifi, bool resetModes = false)
    {
        refreshing = true;
        SelectResolution(resetModes ? AutoModes : Resolution.Items.Cast<ModeChoice>().ToArray(), profile.Resolution);
        SelectRate(FrameRates.Contains(profile.Fps) ? profile.Fps : 60);
        SelectQuality((profile.ImageSettings ?? StreamQuality.FromPreset(profile.Quality, wifi)).Normalize(wifi).Resolve(SelectedMode.Width));
        QuickPreset.SelectedItem = Presets.Contains(profile.Preset) ? profile.Preset : "Custom";
        Placement.SelectedIndex = Math.Max(0, Array.IndexOf(Placements, profile.Placement));
        EncoderMethod.SelectedValue = GetEncoderOption(profile.Encoder).Key;
        LatencyMethod.SelectedValue = profile.Latency is "fast" or "smooth" or "adaptive" ? profile.Latency : "balanced";
        EcoMode.IsChecked = profile.Eco;
        refreshing = false;
    }

    private void SelectQuality(StreamQuality quality)
    {
        qualityBase = quality;
        QualityMode.SelectedIndex = quality.Mode == "legacy" ? 5 : Array.IndexOf(StreamQuality.Modes, quality.Mode);
        ManualTarget.Value = quality.Manual;
        MaxBandwidth.Value = quality.MaxBandwidth;
        LimitBitrate.IsChecked = quality.MaxBandwidth < StreamQuality.MaxBandwidthLimit;
        AdaptiveQuality.IsChecked = quality.Adaptive;
    }

    private void SaveProfile() => StoreSelection(Preferences());

    private void StoreSelection(DisplayPreferences profile)
    {
        string method = SelectedMethod;
        string? serial = SelectedDevice?.Serial ?? profiles.GetValueOrDefault(method)?.Serial;
        var selection = profile with { Serial = serial };
        if (automaticKey != null)
        {
            profiles[automaticKey] = selection;
            profiles[method] = TransportDefault(method) with { Serial = serial };
        }
        else profiles[method] = selection;
        settings = settings with { Serial = serial, Resolution = selection.Resolution, Fps = selection.Fps,
            Transport = method, Quality = null, Profiles = profiles };
    }

    private async void TransportChanged(object sender, SelectionChangedEventArgs e)
    {
        if (!IsLoaded || busy || Transport.SelectedIndex < 0) return;
        requestedSerial = null;
        ResetRecovery();
        RestoreProfile(SelectedMethod);
        SaveProfile();
        SaveSettings();
        SyncDeviceCard();
        await RunConnectionAsync(replace: true);
    }

    private async Task WatchConnectionAsync()
    {
        if (lastRenderedSample is long sample && Environment.TickCount64 - sample > 6000)
        {
            UpdateRenderedFps(null);
            UpdateProfileTools();
        }
        if (closeRequested)
        {
            if (!busy) Close();
            return;
        }
        if (busy || paused || confirmingSetup || layoutDialog != null) return;
        if (rendered && receiverBuild >= 18 && Environment.TickCount64 - lastPositiveFeedback > 15000)
            ScheduleRecovery("feedback-timeout");
        if (await CheckRecoveryAsync()) return;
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
            ? (JsonSerializer.Deserialize<List<UsbDevice>>(result.Output.Trim()) ?? []).Select(device => new AndroidDevice(device.Path, "usb", device.Name) { UsbSerial = device.Serial }).ToList()
            : ParseAdbDevices(result.Output);
        if (usb && devices.Count > 1)
        {
            var duplicate = devices.GroupBy(d => d.UsbSerial, StringComparer.OrdinalIgnoreCase)
                .Where(g => g.Count() > 1).Select(g => g.Key).ToHashSet(StringComparer.OrdinalIgnoreCase);
            devices = devices.Select(d => duplicate.Contains(d.UsbSerial) ? d with { UsbSerial = null } : d).OrderBy(device => device.Serial, StringComparer.OrdinalIgnoreCase)
                .Select((device, index) => device with { SelectionLabel = $"{device.Model} · USB {index + 1}" }).ToList();
        }
        return devices;
    }

    private void ApplyDeviceSnapshot(List<AndroidDevice> devices)
    {
        string? wanted = SelectedDevice?.Serial ?? profiles.GetValueOrDefault(SelectedMethod)?.Serial;
        var preferred = devices.FirstOrDefault(device => string.Equals(device.Serial, requestedSerial ?? wanted, StringComparison.OrdinalIgnoreCase));
        // Accessory mode replaces the bootstrap path. Only use a unique serial
        // for this transition, even when other phones are still plugged in.
        if (IsUsb && requestedSerial == null && SelectedDevice?.UsbSerial is { Length: > 0 } identity)
            preferred = devices.FirstOrDefault(d => string.Equals(d.UsbSerial, identity, StringComparison.OrdinalIgnoreCase));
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
        SelectDeviceProfile();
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
        if (lost && host == owner && !busy && !paused && !IsUsb && !IsWifi)
        {
            SetConnection(ConnectionState.Disconnected);
            await RunConnectionAsync(replace: true);
        }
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
        SelectDeviceProfile();
        refreshing = true;
        SelectResolution(AutoModes, SelectedMode.Key);
        refreshing = false;
        SyncDeviceCard();
        if (paused) SaveOfflineEdits();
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
        if (sender == ApplyButton && IsHostRunning) undo = ActivePreferences();
        ResetRecovery();
        paused = false;
        await RunConnectionAsync(replace: true);
    }

    private async void Stop_Click(object sender, RoutedEventArgs e)
    {
        ResetRecovery();
        paused = true;
        await RunConnectionAsync();
    }

    private async Task RunConnectionAsync(bool replace = false, bool devicesScanned = false, bool compatibility = false)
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
                Status.Text = "Connection paused. Select Connect to resume.";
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

            await StartHostAsync(SelectedDevice, compatibility);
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
        var state = SelectedDevice != null ? ConnectionState.Detected
            : connectionState == ConnectionState.Disconnected ? ConnectionState.Disconnected : ConnectionState.Waiting;
        if (connectionState != state)
        {
            SetConnection(state);
            UpdateButtons();
        }
        ShowWiredStatus();
    }

    private void ReportConnectionFailure(Exception error)
    {
        DiagnosticDetail.Text = error.Message;
        SetConnection(ConnectionState.Error);
        Status.Text = IsWifi ? "Wi-Fi could not start. Open Diagnostics for details."
            : IsUsb ? "USB accessory could not connect. Check the cable or open Diagnostics."
            : "ADB could not connect. Check USB debugging or open Diagnostics.";
        SessionLog.Write($"Connection ({SelectedMethod}): {error.Message}");
        ScheduleRecovery("startup");
        UpdateButtons();
    }

    private async Task StartHostAsync(AndroidDevice? device, bool compatibility = false)
    {
        string hostPath = HostExecutable();
        var config = trial?.Mode ?? Preferences();
        compatibilitySession = compatibility && trial == null;
        if (compatibilitySession) config = CompatibilityMode(config);
        usbLink = null;
        rendered = false;
        firstFrameDeadline = 0;
        waitingForUsbHello = false;
        launched = config;
        activePlacement = config.Placement;
        activePreset = config.Preset;
        receiverBuild = 0;
        androidPreset = 0;
        sessionControls = null;
        temporaryModesSupported = false;
        var mode = AutoModes.FirstOrDefault(m => m.Key == config.Resolution) ?? SelectedMode;
        int fps = config.Fps;
        var quality = config.ImageSettings!;
        string encoder = config.Encoder ?? "auto";
        string latency = config.Latency;
        bool eco = config.Eco && trial == null;
        string? serial = SelectedMethod == "adb" ? device?.Serial : null;
        SetConnection(ConnectionState.Connecting);
        TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "Off";
        Status.Text = IsWifi ? "Starting the encrypted Wi-Fi server…" : "Connecting to your Android device…";
        if (serial != null)
        {
            var installedVersion = await ReadInstalledAndroidVersionAsync(serial);
            bool bundled = File.Exists(BundledAndroidApk);
            if (installedVersion == null || installedVersion < MinimumAndroidVersionCode)
            {
                paused = true;
                SetConnection(ConnectionState.Paused);
                Status.Text = bundled ? "Install the Android app from Settings, then select Connect."
                    : "Install the matching Android APK and select Connect.";
                return;
            }
            // Retire the old receiver before opening the listener. Otherwise its
            // automatic reconnect can submit the previous token to the new host
            // and trigger rollback before the requested mode starts.
            await Adb(serial, ["shell", "am", "force-stop", "dev.addidisplay"]);
        }

        string token = Convert.ToHexString(RandomNumberGenerator.GetBytes(16)).ToLowerInvariant();
        var info = new ProcessStartInfo(hostPath)
        {
            WorkingDirectory = root, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, RedirectStandardInput = true,
            StandardInputEncoding = System.Text.Encoding.ASCII
        };
        List<string> args = ["--token", token, "--encoder", encoder, "--latency", latency,
            "--placement", config.Placement, "--live-touch", ..quality.Arguments()];
        if (trial == null)
        {
            args.AddRange(["--quick-preset", Math.Max(0, Array.IndexOf(Presets, config.Preset)).ToString(),
                "--rejected-rates", RejectedRates().ToString(), "--saved-cap", quality.MaxBandwidth.ToString(),
                "--saved-manual", quality.Manual.ToString()]);
            if (!IsUsb) args.AddRange(["--resolution", mode.Key, "--fps", fps.ToString()]);
        }
        if (compatibilitySession) args.Add("--temporary-mode");
        if (eco) args.Add("--eco");
        if (trial != null) args.Add("--test-pattern");
        if (IsUsb) args.AddRange(["--usb", "--usb-path", device!.Serial, "--resolution", mode.Key, "--fps", fps.ToString(), "--usb-auto"]);
        if (IsWifi) args.AddRange(["--port", "0", "--control"]);
        if (settings.NativeTouch) args.Add(settings.UsesPointer ? "--pointer-touch" : "--software-touch");
        else if (settings.UsesPointer) args.Add("--pointer-default");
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
        running.Exited += (_, _) =>
        {
            ready.TrySetException(new InvalidOperationException("The Windows host exited during startup. See the session log."));
            Dispatcher.BeginInvoke(() =>
            {
                if (host == running && !stoppingHost) trial?.Fail("The test host exited.");
            });
        };
        try { if (!running.Start()) throw new InvalidOperationException("Could not start the Windows host."); }
        catch { running.Dispose(); throw; }
        host = running;
        if (trial == null && !IsWifi) firstFrameDeadline = Environment.TickCount64 + 45000;
        activeResolution = mode.Key;
        automaticRate = fps == 0;
        activeFps = fps;
        // Android can re-enumerate under a new USB path while the picker still
        // represents the same physical device.
        activeDevice = SelectedDevice?.Serial;
        activeImageSettings = quality;
        activeEncoder = encoder;
        activeLatency = latency;
        activeEco = eco;
        running.BeginOutputReadLine();
        running.BeginErrorReadLine();

        int localPort = await ready.Task.WaitAsync(TimeSpan.FromSeconds(5));
        if (IsWifi)
        {
            RefreshWifiAddresses();
            wifiIdentity ??= WifiIdentity.LoadOrCreate(SessionLog.DirectoryPath);
            pairingCredentialsSaved = true;
            wifi = new WifiServer(wifiIdentity, localPort, token, mode.Divisor, fps, (state, name) => WifiEvent(running, state, name));
            ShowWifiWaiting();
            SessionLog.Write("Wi-Fi server started (TLS, local-network discovery)");
        }
        else if (serial != null)
        {
            await Adb(serial, ["reverse", "tcp:27183", "tcp:27183"]);
            activeSerial = serial;
            await Adb(serial, ["shell", "input", "keyevent", "KEYCODE_WAKEUP"]);
            await Adb(serial, ["shell", "am", "start", "-n", "dev.addidisplay/.MainActivity",
                "--es", "token", token, "--es", "resolution", mode.Key, "--ei", "fps", fps.ToString(),
                "--ez", "temporaryMode", trial != null || compatibilitySession ? "true" : "false"]);
            if (connectionState == ConnectionState.Connecting) Status.Text = "Unlock your Android device to show the display.";
        }
    }

    private void ProcessLine(string line, bool error, Process owner)
    {
        if (host != owner || stoppingHost || restartHost) return;
        if (trial != null)
        {
            if (error) trial.Fail(line);
            else
            {
                trial.Read(line);
                if (line.StartsWith("Presentation: "))
                    BenchmarkProgress.Value = trial.Windows;
            }
            return;
        }
        if (line.StartsWith("Display recovery: "))
        {
            Status.Text = line switch
            {
                "Display recovery: restored" => "Extended display restored.",
                "Display recovery: stopped" => "Windows could not restore the display. Leave fullscreen, then select Disconnect and Connect.",
                _ => "Windows changed the display layout. Restoring the extended display…"
            };
            return;
        }
        if (line.StartsWith("Touch mode: ") && int.TryParse(line[12..], out int modeId) && modeId is >= 0 and <= 3)
        {
            var confirmed = settings with { NativeTouch = (modeId & 1) != 0, TouchMethod = modeId >= 2 ? "pointer" : "windows" };
            if (confirmed != settings)
            {
                settings = confirmed;
                updatingTouch = true;
                try { TouchMethod.SelectedIndex = settings.UsesPointer ? 1 : 0; }
                finally { updatingTouch = false; }
                SaveSettings();
                UpdateButtons();
            }
            return;
        }
        if (line.StartsWith("Controls: "))
        {
            ReadSessionControls(line);
            return;
        }
        if (line.StartsWith("Touch: "))
        {
            TouchState.Text = line[7..];
            return;
        }
        if (error)
        {
            layoutDialog?.Close();
            ResetMetrics();
            var reason = IsUsb && (line.StartsWith("USB accessory switch timed out") ||
                line.StartsWith("AOA start request 53 failed")) ? "usb-switch" : "stream";
            if (!IsWifi) ScheduleRecovery(reason);
            DiagnosticDetail.Text = line.Replace("Session: ", "");
            Status.Text = IsWifi ? "Wi-Fi stream interrupted. The server is ready for a reconnect."
                : UsbRecoveryHint(reason) ?? "Connection interrupted. Open addiDisplay on Android or reconnect the cable.";
            SetConnection(ConnectionState.Error);
            UpdateButtons();
            return;
        }
        if (IsUsb && line.StartsWith("AOA start request 53 "))
        {
            Status.Text = "Waiting for Windows to detect the USB accessory…";
            return;
        }
        if (IsUsb && line.StartsWith("USB Android HELLO:"))
        {
            waitingForUsbHello = false;
            Status.Text = "Android responded. Starting video…";
            return;
        }
        if (IsUsb && line.StartsWith("USB accessory ready:"))
        {
            waitingForUsbHello = true;
            Status.Text = UsbRecoveryHint("usb-handshake");
            return;
        }
        if (line.StartsWith("Waiting for Android USB accessory"))
        {
            waitingForUsbHello = true;
            if (!rendered && connectionState == ConnectionState.Connecting && firstFrameDeadline != 0) return;
            layoutDialog?.Close();
            ResetMetrics();
            if (firstFrameDeadline == 0) firstFrameDeadline = Environment.TickCount64 + 45000;
            SetConnection(ConnectionState.Connecting);
            Status.Text = "Open addiDisplay on Android and allow the USB accessory prompt if it appears.";
        }
        if (IsUsb && line.StartsWith("USB link: ")) usbLink = line["USB link: ".Length..];
        if (IsUsb && line.StartsWith("USB quality: encoder kept")) adaptiveEncoding = false;
        if (line.StartsWith("Encoder: "))
        {
            var encoding = Regex.Match(line, @"quality=(\w+) bitrate_mbps=(\d+)");
            if (encoding.Success)
            {
                encoderStatus = ReadEncoderStatus(line);
                SetEncoderFallback("");
                adaptiveEncoding = (IsUsb || (IsWifi && activeImageSettings.Adaptive)) && encoding.Groups[1].Value == "auto";
                ShowEncodingDetail(int.Parse(encoding.Groups[2].Value, CultureInfo.InvariantCulture));
            }
        }
        if (line.StartsWith(EncoderFallbackPrefix, StringComparison.Ordinal))
            SetEncoderFallback(line);
        if (IsWifi && line.StartsWith("Wi-Fi quality: "))
        {
            WifiQualityStatus.Text = line.EndsWith("feedback unavailable")
                ? "Update the Android app to enable automatic quality and Android FPS."
                : "This graphics driver is keeping the current bitrate for this session.";
        }
        if (line.StartsWith("Presentation: ") && connectionState == ConnectionState.Streaming)
            UpdatePresentationMetrics(line);
        if ((IsWifi && line.StartsWith("Wi-Fi metrics: ")) || line.StartsWith("Display metrics: "))
        {
            var feedback = Regex.Match(line, @"rendered_millifps=(\d+) bitrate_mbps=(\d+)");
            if (feedback.Success)
            {
                if (connectionState == ConnectionState.Streaming)
                {
                    double fps = double.Parse(feedback.Groups[1].Value, CultureInfo.InvariantCulture) / 1000;
                    UpdateRenderedFps(fps);
                    if (fps > 0)
                    {
                        lastPositiveFeedback = Environment.TickCount64;
                        if (!rendered) ConfirmRender(owner);
                    }
                }
                ShowEncodingDetail(int.Parse(feedback.Groups[2].Value, CultureInfo.InvariantCulture));
            }
        }
        var dimensions = Regex.Match(line, @"Device: native_width=(\d+) native_height=(\d+)");
        if (dimensions.Success)
        {
            receiverBuild = (int)(ReadMetric(line, "android_build=") ?? 0);
            androidPreset = (int)(ReadMetric(line, "quick=") ?? 0);
            receiverModeId = (int)(ReadMetric(line, "mode_id=") ?? 0);
            receiverRateMask = (int)(ReadMetric(line, "rate_mask=") ?? 0);
            receiverMaxFps = (int)(ReadMetric(line, "max_fps=") ?? 0);
            temporaryModesSupported = ReadMetric(line, "temporary_modes=") == 1;
            refreshing = true;
            SelectRate(SelectedFps);
            negotiatedAuto = ReadMetric(line, "auto_fps=") == 1;
            SelectResolution(ModeChoice.ForSize(int.Parse(dimensions.Groups[1].Value), int.Parse(dimensions.Groups[2].Value)), SelectedMode.Key);
            refreshing = false;
            DeviceDetail.Text = $"{dimensions.Groups[1].Value} × {dimensions.Groups[2].Value} native";
        }
        if (line.StartsWith("Connected: "))
        {
            waitingForUsbHello = false;
            // A new session on the same host invalidates a pending layout decision.
            layoutDialog?.Close();
            ClearStreamMetrics();
            var target = Regex.Match(line, @"Connected: (\d+)x(\d+) @ (\d+) HEVC");
            if (target.Success)
            {
                int width = int.Parse(target.Groups[1].Value);
                int height = int.Parse(target.Groups[2].Value);
                var mode = Resolution.Items.Cast<ModeChoice>().FirstOrDefault(value => value.Divisor == receiverModeId)
                    ?? Resolution.Items.Cast<ModeChoice>().FirstOrDefault(value => value.Width == width && value.Height == height);
                int fps = int.Parse(target.Groups[3].Value);
                bool pending = HasChanges;
                automaticRate = negotiatedAuto;
                ResolveSession(mode, width, height, fps, pending);
            }
            rendered = false;
            firstFrameDeadline = Environment.TickCount64 + 15000;
            restartHost = false;
            SetConnection(ConnectionState.Streaming);
            ActiveTarget.Text = line[11..].Replace(" HEVC", "");
            Status.Text = "Waiting for the first frame on Android…";
            TargetFps.Text = $"Target {activeFps} FPS";
            FpsGraph.Target = activeFps;
            FpsGraph.Maximum = activeFps > 0 ? Math.Ceiling(activeFps * 1.2) : 144;
            int ceiling = activeImageSettings.Mode == "custom" ? activeImageSettings.Manual : activeImageSettings.MaxBandwidth;
            BandwidthGraph.Target = ceiling;
            BandwidthGraph.Maximum = Math.Ceiling(ceiling * 1.2);
        }
        if (connectionState == ConnectionState.Streaming && line.StartsWith("frames=", StringComparison.Ordinal))
        {
            UpdateStreamMetrics(line);
            return;
        }
        UpdateButtons();
    }

    private async Task StopCoreAsync()
    {
        layoutDialog?.Close();
        firstFrameDeadline = 0;
        waitingForUsbHello = false;
        HidePairing();
        wifiDeviceName = null;
        WifiStatus.Text = "";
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
                    running.StandardInput.Close();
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
            TouchState.Text = settings.NativeTouch ? "Waiting for a display session." : "";
            restartHost = false;
        }
        finally { stoppingHost = false; }
    }

    private async void InstallDriver_Click(object sender, RoutedEventArgs e)
    {
        if (busy || refreshingSettings) return;
        string title = InstallDriverLabel.Text;
        if (!ConfirmSetup(title, $"{DriverDetails(displayDriver)}\n\nThis installs a development driver and trusts the addiDisplay Development certificate in the machine Root and Trusted Publishers stores. Only continue on a test PC you control. This stops streaming and requires administrator permission.", title)) return;
        bool installed = await RunSetupAsync("Setting up the Windows display driver…", "install-display.ps1",
            $" -PackageDirectory \"{Path.Combine(root, "driver")}\"", async () =>
            {
                displayDriver = await CheckDisplayDriverAsync();
                return ConfirmDriverReady(displayDriver, "Windows display driver is ready.");
            });
        if (installed) await RunConnectionAsync();
    }

    private bool updatingTouch;
    private void NativeTouchChanged(object sender, RoutedEventArgs e)
    {
        if (!IsLoaded || busy || updatingTouch) return;
        var next = settings with
        {
            NativeTouch = sender is ToggleButton toggle ? toggle.IsChecked == true : settings.NativeTouch,
            TouchMethod = TouchMethod.SelectedIndex == 1 ? "pointer" : "windows"
        };
        if (next == settings) return;
        UpdateTouch(next);
    }

    private void UpdateTouch(SavedSettings next)
    {
        if (IsHostRunning && !paused && !stoppingHost && (next.NativeTouch || settings.NativeTouch))
        {
            try
            {
                var input = host!.StandardInput;
                input.Write(!next.NativeTouch ? '0' : next.UsesPointer ? 'P' : 'W');
                input.Flush();
                TouchState.Text = "Updating touch input…";
            }
            catch (Exception error) when (error is IOException or InvalidOperationException)
            {
                ShowToast("Could not change touch input. Check the connection.", error: true);
                UpdateButtons();
                TouchMethod.SelectedIndex = settings.UsesPointer ? 1 : 0;
                return;
            }
        }
        else TouchState.Text = next.NativeTouch ? "Waiting for a display session." : "Off";
        settings = next;
        SaveSettings();
        UpdateButtons();
    }

    private static string ConfirmDriverReady(DriverStatus status, string success)
    {
        if (status.State is DriverState.Installed or DriverState.UpdateAvailable) return success;
        throw new InvalidOperationException(status.Detail);
    }

    private async void UsbServer_ToggleRequested(object? sender, EventArgs e)
    {
        if (!busy && usbStateKnown) await ChangeUsbServiceAsync(!usbEnabled);
    }

    private async void UsbEnable_Click(object sender, RoutedEventArgs e) => await ChangeUsbServiceAsync(true);
    private async void UsbRepair_Click(object sender, RoutedEventArgs e) => await ChangeUsbServiceAsync(true, repair: true);

    private async Task ChangeUsbServiceAsync(bool enable, bool repair = false)
    {
        if (busy) return;
        string action = repair ? "Repair" : enable ? "Enable" : "Disable";
        string consequences = enable
            ? UsbFileTransferNotice.Text
            : "Reconnect the USB cable afterward to restore file transfer.";
        if (!ConfirmSetup($"{action} USB accessory service",
                $"This stops the active stream and requires Windows administrator permission. {consequences}", action)) return;

        bool changed = await RunSetupAsync(enable ? "Setting up the USB accessory service…" : "Restoring Windows file transfer…",
            enable ? "install-usb.ps1" : "uninstall-usb.ps1",
            enable ? $" -PackageDirectory \"{Path.Combine(root, "usb-driver")}\"" : "", () =>
            {
                if (!usbStateKnown || usbEnabled != enable)
                    throw new InvalidOperationException("Windows could not confirm the USB driver change. Reconnect the device and check Settings.");
                return Task.FromResult(repair ? "USB accessory service repaired." : enable
                    ? "USB accessory service enabled." : "USB accessory service disabled. Reconnect the cable.");
            }, refreshUsb: true);
        if (changed) await RunConnectionAsync();
    }

    private async Task<bool> RunSetupAsync(string message, string script, string extra, Func<Task<string>> verify, bool refreshUsb = false)
    {
        connectionRevision++;
        busy = true;
        setupOperation = message;
        SettingsFeedback.Visibility = Visibility.Collapsed;
        UpdateButtons();
        try
        {
            string installer = Path.Combine(root, "tools", script);
            if (!File.Exists(installer))
                throw new FileNotFoundException("Extract the complete Windows bundle to restore the installer.");
            await StopCoreAsync();
            SetConnection(paused ? ConnectionState.Paused : ConnectionState.Waiting);
            var start = new ProcessStartInfo("powershell.exe")
            {
                UseShellExecute = true, Verb = "runas", WindowStyle = ProcessWindowStyle.Hidden,
                Arguments = $"-NoProfile -ExecutionPolicy Bypass -File \"{installer}\"{extra} -ReportDirectory \"{SessionLog.DirectoryPath}\""
            };
            using var install = Process.Start(start) ?? throw new InvalidOperationException("The installer did not start.");
            await install.WaitForExitAsync();
            if (refreshUsb) await RefreshUsbStateAsync();
            if (install.ExitCode != 0)
            {
                if (script == "install-display.ps1") displayDriver = await CheckDisplayDriverAsync();
                throw new InvalidOperationException($"Windows setup exited with code {install.ExitCode}. Open session logs for the installer output.");
            }
            ShowToast(await verify());
            return true;
        }
        catch (Exception error)
        {
            string detail = error is Win32Exception { NativeErrorCode: 1223 }
                ? "Windows administrator permission was canceled. Try the action again when ready." : error.Message;
            ShowSettingsError(detail);
            if (SettingsPage.Visibility != Visibility.Visible) Status.Text = detail;
            ShowToast("Windows setup did not finish.", error: true);
            SessionLog.Write("Setup: " + error.Message);
            retryAfter = Environment.TickCount64 + 5000;
            return false;
        }
        finally
        {
            setupOperation = null;
            busy = false;
            UpdateButtons();
        }
    }

    private void Logs_Click(object sender, RoutedEventArgs e)
    {
        try
        {
            Directory.CreateDirectory(SessionLog.DirectoryPath);
            Process.Start(new ProcessStartInfo("explorer.exe", SessionLog.DirectoryPath) { UseShellExecute = true });
        }
        catch (Exception error)
        {
            SessionLog.Write("Open session logs: " + error.Message);
            ShowGuideError("Could not open the log folder. Open %LOCALAPPDATA%\\addiDisplay in File Explorer.");
        }
    }

    private async void OnClosing(object? sender, CancelEventArgs e)
    {
        if (closing) return;
        e.Cancel = true;
        if (!closeRequested && IsVisible && connectionState == ConnectionState.Streaming && !ConfirmStreamingClose()) return;
        closeRequested = true;
        benchmarkCancellation?.Cancel();
        if (busy) return;
        busy = true;
        UpdateButtons();
        try
        {
            await StopCoreAsync();
            watcher.Stop();
            toastTimer?.Stop();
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
            _ = Dispatcher.BeginInvoke(RestoreFromTray);
            UpdateButtons();
        }
    }
}
