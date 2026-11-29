using System.Collections;
using System.ComponentModel;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private sealed record GuideCheck(string Key, string Title, string State, string Instructions, string? Backend = null);
    private GuideCheck[] guideChecks = [];
    private int guideRevision;
    private bool selectingGuideMethod;

    private void OpenConnectionGuide()
    {
        DiagnosticsNav.IsChecked = true;
        selectingGuideMethod = true;
        GuideMethod.SelectedIndex = Transport.SelectedIndex;
        selectingGuideMethod = false;
        _ = RunGuideAsync();
    }

    private void ConnectionGuide_Click(object sender, RoutedEventArgs e) => OpenConnectionGuide();
    private async void RunGuide_Click(object sender, RoutedEventArgs e) => await RunGuideAsync();
    private async void GuideMethod_Changed(object sender, SelectionChangedEventArgs e)
    {
        if (IsLoaded && !selectingGuideMethod) await RunGuideAsync();
    }

    private async void GuideDisplay_Click(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        await InstallDisplayAsync();
        await RunGuideAsync();
    }

    private async void GuideUsb_Click(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        await ChangeUsbServiceAsync(true);
        await RunGuideAsync();
    }

    private void OpenGuideConnection_Click(object sender, RoutedEventArgs e)
    {
        if (busy || GuideMethod.SelectedIndex < 0) return;
        DashboardNav.IsChecked = true;
        Transport.SelectedIndex = GuideMethod.SelectedIndex;
        if (IsWifi) WifiNetworkOptions.IsExpanded = true;
    }

    private async Task RunGuideAsync()
    {
        if (GuideMethod.SelectedIndex < 0)
        {
            GuideMethod.SelectedIndex = Transport.SelectedIndex;
            return;
        }
        int revision = ++guideRevision;
        string method = Methods[GuideMethod.SelectedIndex];
        guideChecks = [];
        GuideResults.ItemsSource = null;
        GuideDisplay.Visibility = GuideUsb.Visibility = GuideAdb.Visibility = Visibility.Collapsed;
        ExportGuide.IsEnabled = false;
        GuideSummary.Text = "Checking compatibility…";
        var checks = await Task.WhenAll(CheckDisplayAsync(), CheckEncoderAsync(), CheckTransportAsync(method));
        if (revision != guideRevision || closing) return;
        guideChecks = checks;
        GuideResults.ItemsSource = checks;
        GuideDisplay.Visibility = checks[0].State == "setup" ? Visibility.Visible : Visibility.Collapsed;
        GuideUsb.Visibility = checks[2].Key == "usbDriver" && checks[2].State == "setup" ? Visibility.Visible : Visibility.Collapsed;
        GuideAdb.Visibility = checks[2].Key == "adb" && checks[2].State == "missing" ? Visibility.Visible : Visibility.Collapsed;
        GuideSummary.Text = checks.All(check => check.State == "ready")
            ? "This PC passed the selected checks. Open addiDisplay on Android and connect."
            : "Follow the instructions below, then run the checks again.";
        ExportGuide.IsEnabled = true;
    }

    private async Task<GuideCheck> CheckDisplayAsync()
    {
        const string key = "displayDriver";
        try
        {
            var result = await RunAsync(HostExecutable(), ["--display-status"]);
            if (result.Code == 0 && result.Output.Trim() == "ready")
                return new(key, "Virtual display · Ready", "ready", "Windows exposes the addiDisplay display driver.");
            if (result.Code == 0 && result.Output.Trim() == "unavailable")
                return new(key, "Virtual display · Setup needed", "setup", "Install or repair the Windows display driver.");
        }
        catch (FileNotFoundException) { return new(key, "Virtual display · Host missing", "missing", "Extract the complete Windows bundle."); }
        catch (Exception) { }
        return new(key, "Virtual display · Check unavailable", "unknown", "Open session logs or check the driver in Windows Device Manager.");
    }

    private async Task<GuideCheck> CheckEncoderAsync()
    {
        const string key = "hardwareEncoder";
        try
        {
            var result = await RunAsync(HostExecutable(), ["--encoder-check"], 15000);
            if (result.Code == 0)
            {
                string backend = result.Output.Trim() switch
                {
                    "backend=NVENC" => "NVENC",
                    "backend=Intel" => "Intel",
                    "backend=AMD" => "AMD",
                    _ => ""
                };
                if (backend.Length > 0)
                    return new(key, $"Hardware HEVC · {backend} ready", "ready", "The encoder produced a 720p/60 test stream. Your selected mode also depends on the Android hardware decoder.", backend);
            }
            else return new(key, "Hardware HEVC · Test failed", "failed", "Check for an up-to-date NVIDIA, Intel or AMD graphics driver with hardware HEVC encoding.");
        }
        catch (FileNotFoundException) { return new(key, "Hardware HEVC · Host missing", "missing", "Extract the complete Windows bundle."); }
        catch (Exception) { }
        return new(key, "Hardware HEVC · Check unavailable", "unknown", "Try the check again. GPU resources may be busy.");
    }

    private async Task<GuideCheck> CheckTransportAsync(string method)
    {
        try
        {
            if (method == "wifi") return await Task.Run(CheckWifiSetup);
            if (method == "usb" && !await IsUsbDriverInstalledAsync())
                return new("usbDriver", "USB accessory · Setup needed", "setup", "Enable the USB accessory service for a supported device, then reconnect the cable.");
            var devices = await ReadDevicesAsync(method);
            if (devices.Any(device => device.Available))
                return new(method, "Android device · Detected", "ready", "Open addiDisplay with the same connection method on Android.");
            if (method == "adb" && devices.Any(device => device.State == "unauthorized"))
                return new(method, "ADB · Permission needed", "permission", "Unlock Android and approve the USB debugging prompt.");
            return new(method, "Android device · Waiting", "waiting", method == "usb"
                ? "Use a data cable, unlock Android, and select File transfer if prompted. Wi-Fi is available for devices without a supported USB accessory binding."
                : "Connect a data cable, enable USB debugging and unlock Android.");
        }
        catch (Win32Exception error) when (method == "adb" && error.NativeErrorCode is 2 or 3)
        {
            return new(method, "ADB · Platform Tools missing", "missing", "Install Android Platform Tools and add adb to PATH, then restart addiDisplay.");
        }
        catch (Exception)
        {
            return new(method, "Connection · Check unavailable", "unknown", "Check the cable or local network and try again.");
        }
    }

    private GuideCheck CheckWifiSetup()
    {
        const string key = "wifi";
        if (WifiIdentity.Addresses().Length == 0)
            return new(key, "Wi-Fi · No local network", "waiting", "Connect Windows and Android to the same reachable network.");

        var policyType = Type.GetTypeFromProgID("HNetCfg.FwPolicy2");
        if (policyType == null) throw new InvalidOperationException("Windows Firewall policy is unavailable.");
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
        if (activeProfiles != 0 && (activeProfiles & videoProfiles & discoveryProfiles) == activeProfiles)
            return new(key, "Wi-Fi · Rules found", "ready", "Open Wi-Fi in Dashboard and scan the pairing QR from Android.");
        return new(key, "Wi-Fi · Check firewall setup", "setup",
            "Open the connection and expand Network and firewall. Apply the app-specific rules for your network. If Windows labels the network Public, allow that profile only when you intend to use it.");
    }

    private string GuideReport()
    {
        // Export only values produced by our check code. Raw log, device,
        // firewall and process strings never enter the report.
        var report = new
        {
            schema = 1,
            appVersion = typeof(MainWindow).Assembly.GetName().Version?.ToString(3),
            windowsBuild = Environment.OSVersion.Version.Build,
            transport = Methods[GuideMethod.SelectedIndex],
            checks = guideChecks.Select(check => new { check = check.Key, state = check.State, backend = check.Backend })
        };
        return JsonSerializer.Serialize(report, new JsonSerializerOptions { WriteIndented = true });
    }

    private void ExportGuide_Click(object sender, RoutedEventArgs e)
    {
        if (guideChecks.Length == 0 || GuideMethod.SelectedIndex < 0) return;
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
            File.WriteAllText(dialog.FileName, GuideReport());
            GuideSummary.Text = "Diagnostic report saved.";
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            GuideSummary.Text = "The report could not be saved. Choose a writable folder.";
        }
    }
}
