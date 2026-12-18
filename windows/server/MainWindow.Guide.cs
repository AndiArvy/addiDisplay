using System.Collections;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private sealed record GuideCheck(string Key, string Title, string State, string Instructions,
        string? ActionLabel = null, string? Backend = null)
    {
        public string Icon => Tone switch
        {
            "Success" => "\uE73E", "Warning" => "\uE7BA", "Error" => "\uEA39", _ => "\uE946"
        };

        public bool ShowInstructions => Tone is "Error" or "Warning";

        public string Tone => State switch
        {
            "ready" => "Success",
            "failed" or "missing" => "Error",
            "setup" or "permission" or "waiting" or "update" => "Warning",
            _ => "Muted"
        };

        public string Status => State switch
        {
            "ready" => "Passed",
            "failed" => "Failed",
            "missing" => "Missing",
            "setup" => "Action needed",
            "permission" => "Permission needed",
            "waiting" => "Waiting",
            "update" => "Update available",
            "idle" => "Inactive",
            "checking" => "Checking…",
            "unknown" => "Unavailable",
            _ => "Not checked"
        };
    }

    private readonly ObservableCollection<GuideCheck> guideChecks = [];
    private DateTimeOffset? guideCompletedAt, streamStartedAt;
    private bool checkingGuide;
    private int guideRevision;

    private Version? usbPackage;
    private async void Compatibility_Click(object sender, RoutedEventArgs e)
    {
        OpenConnectionGuide();
        await RunGuideAsync();
    }

    private void ShowApk_Click(object sender, RoutedEventArgs e)
    {
        if (!File.Exists(BundledAndroidApk)) { ShowSettingsError("Extract the complete package to get the Android APK."); return; }
        OpenLink(root);
    }

    private void OpenConnectionGuide()
    {
        DiagnosticsNav.IsChecked = true;
        GuideMethod.SelectedIndex = Transport.SelectedIndex;
    }

    private void ConnectionGuide_Click(object sender, RoutedEventArgs e) => OpenConnectionGuide();
    private async void RunGuide_Click(object sender, RoutedEventArgs e) => await RunGuideAsync();

    private void GuideMethod_Changed(object sender, SelectionChangedEventArgs e)
    {
        guideRevision++;
        guideChecks.Clear();
        guideCompletedAt = null;
        GuideSummary.Text = "Run checks to see the status of Windows components and the selected connection.";
        GuideTime.Visibility = GuideFeedback.Visibility = Visibility.Collapsed;
        UpdateGuideControls();
        UpdateConnectionHealth();
    }

    private async void GuideAction_Click(object sender, RoutedEventArgs e)
    {
        if (busy || checkingGuide || sender is not Button { Tag: string key }) return;
        switch (key)
        {
            case "client":
            case "displayDriver":
            case "usbDriver":
                SettingsNav.IsChecked = true;
                FrameworkElement target = key switch
                {
                    "client" => ShowApkButton,
                    "displayDriver" => InstallDriverButton,
                    _ => UsbServerToggle
                };
                await Dispatcher.InvokeAsync(() =>
                {
                    if (SettingsPage.Visibility != Visibility.Visible) return;
                    target.BringIntoView();
                    target.Focus();
                }, System.Windows.Threading.DispatcherPriority.Loaded);
                break;
            case "adbAvailability":
                OpenLink("https://developer.android.com/tools/releases/platform-tools");
                break;
            case "usb":
            case "adb":
                if (guideChecks.Any(c => c.Key == key && c.State == "setup")) OpenGuideConnection();
                else await RunGuideAsync();
                break;
            case "wifiFirewall":
            case "network":
                OpenGuideConnection();
                if (IsWifi) WifiNetworkOptions.IsExpanded = true;
                break;
            default:
                await RunGuideAsync();
                break;
        }
    }

    private void OpenGuideConnection_Click(object sender, RoutedEventArgs e) => OpenGuideConnection();

    private void OpenGuideConnection()
    {
        if (!GuideSetup.IsEnabled) return;
        DashboardNav.IsChecked = true;
        Transport.SelectedIndex = GuideMethod.SelectedIndex;
    }

    private void UpdateGuideControls()
    {
        bool canSwitch = connectionState != ConnectionState.Streaming || GuideMethod.SelectedIndex == Transport.SelectedIndex;
        GuideSetup.IsEnabled = !busy && GuideMethod.SelectedIndex >= 0 && canSwitch;
        GuideSetup.ToolTip = canSwitch ? null : "Disconnect the current stream before changing connection methods.";
        RunGuide.IsEnabled = GuideMethod.SelectedIndex >= 0 && !checkingGuide && !busy;
        GuideMethod.IsEnabled = !checkingGuide;
        GuideResults.IsEnabled = !checkingGuide && !busy;
        ExportGuide.IsEnabled = CopyGuide.IsEnabled = guideCompletedAt.HasValue && !checkingGuide;
    }

    private void UpdateConnectionHealth()
    {
        var stream = StreamCheck(SelectedMethod);
        DiagnosticState.Text = Badge.Text;
        DiagnosticIcon.Text = stream.Icon;
        DiagnosticIcon.SetResourceReference(TextBlock.ForegroundProperty, stream.Tone);
        DiagnosticLiveDetail.Text = $"{ConnectionMethodLabel} · {stream.Instructions}";
        var components = GuideMethod.SelectedIndex == Transport.SelectedIndex
            ? guideChecks.Where(check => check.Key is "displayDriver" or "usbDriver" or "adbAvailability" or "wifiFirewall")
                .Select(check => $"{check.Title}: {check.Status.ToLowerInvariant()}").ToArray()
            : [];
        DiagnosticComponents.Text = components.Length > 0
            ? string.Join(" · ", components) : "Driver and service checks pending.";
        SessionStatus.Text = streamStartedAt is DateTimeOffset start
            ? $"Stream started {start.ToLocalTime():g} · {ConnectionMethodLabel}" : "No active stream";
        DiagnosticErrorDetails.Visibility = connectionState == ConnectionState.Error && !string.IsNullOrWhiteSpace(DiagnosticDetail.Text)
            ? Visibility.Visible : Visibility.Collapsed;
    }

    private async Task RunGuideAsync()
    {
        if (busy || checkingGuide || GuideMethod.SelectedIndex < 0) return;
        string method = Methods[GuideMethod.SelectedIndex];
        int revision = guideRevision;
        checkingGuide = true;
        guideCompletedAt = null;
        GuideTime.Visibility = GuideFeedback.Visibility = Visibility.Collapsed;
        guideChecks.Clear();
        UpdateGuideControls();

        var checks = new List<(string Key, string Title, Func<Task<GuideCheck>> Run)>
        {
            ("displayDriver", "Windows display driver", CheckDisplayAsync),
            ("hardwareEncoder", "Hardware HEVC", () => CheckEncoderAsync(method))
        };
        if (method == "usb") checks.Add(("usbDriver", "USB accessory service", CheckUsbAsync));
        if (method == "adb") checks.Add(("adbAvailability", "ADB availability", CheckAdbAsync));
        if (method == "wifi")
        {
            checks.Add(("network", "Local network", () => Task.Run(CheckNetwork)));
            checks.Add(("wifiFirewall", "Windows Firewall", () => Task.Run(CheckWifiSetup)));
        }
        else checks.Add((method, "Android device", () => CheckDeviceAsync(method)));
        checks.Add(("client", "Android client", () => Task.FromResult(ClientCheck(method))));
        checks.Add(("virtualDisplay", "Virtual display", () => Task.FromResult(VirtualDisplayCheck(method))));
        checks.Add(("stream", "Video stream", () => Task.FromResult(StreamCheck(method))));

        foreach (var check in checks)
            guideChecks.Add(new(check.Key, check.Title, "pending", "Waiting for the previous checks."));
        try
        {
            for (int index = 0; index < checks.Count; index++)
            {
                var check = checks[index];
                GuideSummary.Text = $"Checking {index + 1} of {checks.Count} · {check.Title}";
                guideChecks[index] = new(check.Key, check.Title, "checking", "Check in progress.");
                GuideCheck result;
                try { result = await check.Run(); }
                catch (Exception error)
                {
                    SessionLog.Write($"Diagnostics ({check.Key}): {error.Message}");
                    result = new(check.Key, check.Title, "unknown", "The check did not finish. Open session logs for details.");
                }
                if (closing || revision != guideRevision) return;
                guideChecks[index] = result;
            }
            guideCompletedAt = DateTimeOffset.Now;
            GuideTime.Text = $"Last checked {guideCompletedAt.Value:g}";
            GuideTime.Visibility = Visibility.Visible;
            GuideSummary.Text = guideChecks.Any(check => check.Tone is "Error" or "Warning" || check.State == "unknown")
                ? "Checks complete. Expand a result for details and next steps."
                : connectionState == ConnectionState.Streaming && method == SelectedMethod
                    ? "Checks complete. A stream is active."
                    : "Checks complete. Open connection setup to start a stream.";
        }
        finally
        {
            checkingGuide = false;
            if (!closing)
            {
                UpdateGuideControls();
                UpdateConnectionHealth();
            }
        }
    }

    private async Task<GuideCheck> CheckDisplayAsync()
    {
        var status = displayDriver = await CheckDisplayDriverAsync();
        string state = status.State switch
        {
            DriverState.Installed => "ready",
            DriverState.UpdateAvailable => "update",
            DriverState.NotInstalled => "missing",
            DriverState.Error => "failed",
            _ => "unknown"
        };
        return new("displayDriver", "Windows display driver", state, DriverDetails(status),
            state == "ready" ? null : "Open driver settings");
    }

    private async Task<GuideCheck> CheckEncoderAsync(string method)
    {
        const string key = "hardwareEncoder";
        const string title = "Hardware HEVC";
        var preference = GetEncoderOption(method == SelectedMethod ? SelectedEncoder : profiles.GetValueOrDefault(method)?.Encoder);
        if (IsHostRunning || connectionState is ConnectionState.Connecting or ConnectionState.Streaming)
        {
            if (method == SelectedMethod && encoderStatus is { } active && activeEncoder == preference.Key)
                return new(key, title, "ready", $"The current session initialized {active.Label}.{EncoderNote(EncoderFallback.Text)}",
                    Backend: active.Backend);
            return new(key, title, "pending", $"Disconnect the current session to test {preference.Label}.");
        }
        try
        {
            var result = await RunAsync(HostExecutable(), ["--encoder-check", "--encoder", preference.Key], 15000);
            if (result.Code == 0 && ReadEncoderStatus(result.Output) is { } encoder)
            {
                string fallback = result.Output.Split('\n').FirstOrDefault(line =>
                    line.StartsWith(EncoderFallbackPrefix, StringComparison.Ordinal))?.TrimEnd() ?? "";
                return new(key, title, "ready", $"{encoder.Label} produced a 720p / 60 FPS test stream.{EncoderNote(fallback)}",
                    Backend: encoder.Backend);
            }
            if (result.Code != 0)
            {
                string detail = result.Output.Trim();
                return new(key, title, "failed", detail.Length > 0 ? detail : $"{preference.Label} could not start the HEVC test.");
            }
        }
        catch (FileNotFoundException)
        {
            return new(key, title, "missing", "Extract the complete Windows bundle to restore the host.");
        }
        return new(key, title, "unknown", "The encoder returned an unrecognized result. Check session logs.");
    }

    private static string EncoderNote(string fallback) => fallback.Length == 0 ? "" : $"\n{fallback}";

    private async Task<GuideCheck> CheckUsbAsync()
    {
        var package = await ReadDriverPackageAsync("USBDevice", "AddiUsb.inf");
        usbPackage = package.Version;
        if (!package.Checked) return new("usbDriver", "USB accessory service", "unknown", "Could not read the Windows driver store.");
        return package.Found
            ? new("usbDriver", "USB accessory service", "ready", $"Windows has the USB accessory package {usbPackage}.")
            : new("usbDriver", "USB accessory service", "missing", "Enable the USB accessory service in Settings.", "Open Settings");
    }

    private async Task<GuideCheck> CheckAdbAsync()
    {
        try
        {
            var result = await RunAsync(adb, ["version"]);
            return result.Code == 0 && result.Output.Contains("Android Debug Bridge", StringComparison.OrdinalIgnoreCase)
                ? new("adbAvailability", "ADB availability", "ready", "Android Platform Tools are available.")
                : new("adbAvailability", "ADB availability", "failed", "ADB did not report a version. Check your Platform Tools installation.", "Get Platform Tools");
        }
        catch (Win32Exception error) when (error.NativeErrorCode is 2 or 3)
        {
            return new("adbAvailability", "ADB availability", "missing", "Install Android Platform Tools and add adb to PATH. Then restart addiDisplay.", "Get Platform Tools");
        }
    }

    private async Task<GuideCheck> CheckDeviceAsync(string method)
    {
        const string title = "Android device";
        if (guideChecks.Any(check => (check.Key == "usbDriver" && check.State != "ready")
            || (check.Key == "adbAvailability" && check.State is "missing" or "failed")))
            return new(method, title, "pending", "Complete the service or Platform Tools check first.");
        var devices = await ReadDevicesAsync(method);
        if (devices.Count(device => device.Available) > 1 && (method != SelectedMethod || SelectedDevice == null))
            return new(method, title, "setup", "Choose the intended device on the Dashboard.", "Choose device");
        if (devices.Any(device => device.Available))
            return new(method, title, "ready", "Windows can see an available Android device.");
        if (method == "adb" && devices.Any(device => device.State == "unauthorized"))
            return new(method, title, "permission", "Unlock Android and approve the USB debugging prompt.", "Check again");
        return new(method, title, "waiting", method == "usb"
            ? "Connect a USB data cable. If Android prompts for a USB mode, select File transfer."
            : "Connect a USB data cable, then enable USB debugging and unlock Android.", "Refresh devices");
    }

    private static GuideCheck CheckNetwork() => WifiIdentity.Addresses().Length > 0
        ? new("network", "Local network", "ready", "Windows has a local IPv4 address. Use the same network on Android.")
        : new("network", "Local network", "waiting", "Connect Windows and Android to the same network, then refresh the addresses.", "Open Wi-Fi setup");

    private GuideCheck CheckWifiSetup()
    {
        const string key = "wifiFirewall";
        const string title = "Windows Firewall";
        var policyType = Type.GetTypeFromProgID("HNetCfg.FwPolicy2")
            ?? throw new InvalidOperationException("Windows Firewall policy is unavailable.");
        dynamic policy = Activator.CreateInstance(policyType)!;
        int activeProfiles = policy.CurrentProfileTypes;
        int videoProfiles = 0, discoveryProfiles = 0;
        string executable = Path.Combine(root, "addiDisplay.exe");
        foreach (dynamic rule in (IEnumerable)policy.Rules)
        {
            string? name = rule.Name;
            if (name is not ("addiDisplay Wi-Fi encrypted video" or "addiDisplay Wi-Fi discovery")) continue;
            if (!(bool)rule.Enabled || (int)rule.Direction != 1 || (int)rule.Action != 1 ||
                !string.Equals(executable, (string?)rule.ApplicationName, StringComparison.OrdinalIgnoreCase) ||
                !string.Equals("LocalSubnet", (string?)rule.RemoteAddresses, StringComparison.OrdinalIgnoreCase)) continue;

            if ((int)rule.Protocol == 6 && (string?)rule.LocalPorts == "27184") videoProfiles |= (int)rule.Profiles;
            if ((int)rule.Protocol == 17 && (string?)rule.LocalPorts == "27185") discoveryProfiles |= (int)rule.Profiles;
        }
        return activeProfiles != 0 && (activeProfiles & videoProfiles & discoveryProfiles) == activeProfiles
            ? new(key, title, "ready", "The app-specific rules cover the active network profiles.")
            : new(key, title, "setup", "Apply the app-specific rules for the networks you use in Dashboard under Network and firewall.", "Open Wi-Fi setup");
    }

    private GuideCheck ClientCheck(string method)
    {
        const string title = "Android client";
        if (method != SelectedMethod) return new("client", title, "idle", "Select this connection method in Dashboard to check the Android session.");
        if (connectionState == ConnectionState.Streaming && receiverBuild > 0)
            return receiverBuild >= BundledAndroidVersionCode
                ? new("client", title, "ready", $"Android build {receiverBuild} supports the bundled features.")
                : new("client", title, "setup", $"Android build {receiverBuild}. Update to build {BundledAndroidVersionCode} for all controls.", "Open Settings");
        if (connectionState == ConnectionState.Streaming || (IsWifi && !string.IsNullOrWhiteSpace(wifiDeviceName)))
            return new("client", title, "ready", "Session established. Receiver version unavailable. Update Android for all controls.");
        return new("client", title, connectionState is ConnectionState.Ready or ConnectionState.Connecting ? "waiting" : "idle",
            IsWifi ? "Open addiDisplay on Android and choose Wi-Fi. Scan the QR code for a new pairing."
                : "Install the bundled APK, use a USB data cable and allow the accessory prompt. USB debugging is optional for USB Accessory.", "Open Settings");
    }

    private GuideCheck VirtualDisplayCheck(string method) => method == SelectedMethod && connectionState == ConnectionState.Streaming
        ? new("virtualDisplay", "Virtual display", "ready", "The host is capturing the addiDisplay virtual display.")
        : new("virtualDisplay", "Virtual display", "idle", "Start a stream with this method to check the active virtual display.");

    private GuideCheck StreamCheck(string method)
    {
        const string title = "Video stream";
        if (method != SelectedMethod) return new("stream", title, "idle", "This method is inactive.");
        return connectionState switch
        {
            ConnectionState.Streaming when rendered => new("stream", title, "ready", "Android confirmed the first displayed frame."),
            ConnectionState.Streaming => new("stream", title, "waiting", "Waiting for Android to render the first frame."),
            ConnectionState.Error => new("stream", title, "failed", "The stream could not connect. Expand Connection details or open session logs."),
            ConnectionState.Connecting => new("stream", title, "waiting", "The host is establishing a connection."),
            ConnectionState.Ready when IsWifi => new("stream", title, "waiting", "Listening for an Android device."),
            ConnectionState.Detected => new("stream", title, "waiting", "Complete connection setup for the detected device."),
            ConnectionState.Disconnected => new("stream", title, "waiting", IsWifi
                ? "Android disconnected. The Wi-Fi listener is waiting for a new session."
                : "Android disconnected. Waiting for the device to return."),
            ConnectionState.Paused => new("stream", title, "idle", "Auto-connect is paused."),
            _ => new("stream", title, "idle", "No active stream.")
        };
    }

    private string GuideReport()
    {
        // Serialize check codes produced by the app. Device, process, and log strings stay local.
        var report = new
        {
            schema = 3,
            androidBuild = receiverBuild,
            displayDriverVersion = displayDriver.Package?.ToString(),
            usbDriverVersion = usbPackage?.ToString(),
            recentFailure,
            mode = rendered ? new { size = streamingSize, fps = activeFps, placement = activePlacement } : null,
            session = activeWindows > 0 ? SessionMetrics() : previousSummary,
            appVersion = typeof(MainWindow).Assembly.GetName().Version?.ToString(3),
            windowsBuild = Environment.OSVersion.Version.Build,
            transport = Methods[GuideMethod.SelectedIndex],
            checkedAtUtc = guideCompletedAt?.UtcDateTime,
            checks = guideChecks.Select(check => new { check = check.Key, state = check.State, backend = check.Backend })
        };
        return JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true });
    }

    private void CopyGuide_Click(object sender, RoutedEventArgs e)
    {
        if (!guideCompletedAt.HasValue) return;
        string summary = $"addiDisplay diagnostics · {GuideMethod.SelectedItem} · {guideCompletedAt.Value:g}\n"
            + string.Join("\n", guideChecks.Select(check => $"{check.Title} — {check.Status}"));
        try { Clipboard.SetText(summary); ShowToast("Diagnostic summary copied."); GuideFeedback.Visibility = Visibility.Collapsed; }
        catch (System.Runtime.InteropServices.ExternalException) { ShowGuideError("The clipboard is busy. Try copying again."); }
    }

    private void ExportGuide_Click(object sender, RoutedEventArgs e)
    {
        if (!guideCompletedAt.HasValue) return;
        string json = GuideReport();
        var preview = CreateConfirmationWindow("Preview support report", 530);
        var body = new StackPanel { Margin = new Thickness(20) };
        body.Children.Add(new TextBox { Text = json, IsReadOnly = true, Height = 320, AcceptsReturn = true,
            TextWrapping = TextWrapping.Wrap, VerticalScrollBarVisibility = ScrollBarVisibility.Auto });
        var save = new Button { Content = "Save locally…", Margin = new Thickness(0, 12, 0, 0) };
        save.Click += (_, _) => preview.DialogResult = true;
        body.Children.Add(save);
        preview.Content = body;
        if (preview.ShowDialog() != true) return;
        var dialog = new SaveFileDialog
        {
            FileName = "addiDisplay-diagnostics",
            DefaultExt = ".json",
            Filter = "JSON report (*.json)|*.json",
            AddExtension = true
        };
        if (dialog.ShowDialog(this) != true) return;
        try
        {
            File.WriteAllText(dialog.FileName, json);
            GuideFeedback.Visibility = Visibility.Collapsed;
            ShowToast("Diagnostic report exported.");
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            ShowGuideError("The report could not be saved. Choose a writable folder.");
        }
    }

    private void ShowGuideError(string message)
    {
        GuideFeedback.Text = message;
        GuideFeedback.Visibility = Visibility.Visible;
        GuideFeedback.SetResourceReference(TextBlock.ForegroundProperty, "Error");
    }
}
