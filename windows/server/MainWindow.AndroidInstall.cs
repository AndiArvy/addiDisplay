using System.ComponentModel;
using System.IO;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Controls;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private const string AndroidInstallRequiresDisconnectMessage = "End the current display connection before installing the Android app.";
    private string BundledAndroidApk => Path.Combine(root, "addiDisplay.apk");
    private bool AndroidInstallRequiresDisconnect => connectionState is ConnectionState.Connecting or ConnectionState.Streaming;

    public static int? InstalledVersionCode(string package)
    {
        var match = Regex.Match(package, @"(?m)^\s*versionCode=(\d+)\b");
        return int.TryParse(match.Groups[1].Value, out int code) && code > 0 ? code : null;
    }

    private async Task<int?> ReadInstalledAndroidVersionAsync(string serial)
    {
        string package = await Adb(serial, ["shell", "dumpsys", "package", "dev.addidisplay"]);
        return InstalledVersionCode(package);
    }

    private Task<string> InstallBundledAndroidAsync(string serial, int timeout) =>
        Adb(serial, ["install", "-r", BundledAndroidApk], timeout);

    private async void InstallAndroid_Click(object sender, RoutedEventArgs e) => await InstallAndroidAppAsync();

    private async Task InstallAndroidAppAsync()
    {
        if (busy || AndroidInstallRequiresDisconnect || closeRequested) return;
        if (!File.Exists(BundledAndroidApk))
        {
            ShowSettingsError("Android APK missing. Extract the complete addiDisplay Windows bundle and try again.");
            return;
        }

        connectionRevision++;
        busy = true;
        setupOperation = "Looking for ADB devices…";
        SettingsFeedback.Visibility = Visibility.Collapsed;
        UpdateButtons();
        bool adbReportedSuccess = false;
        try
        {
            var devices = await ReadDevicesAsync("adb");
            if (closeRequested) return;
            var available = devices.Where(device => device.Available)
                .Select(device => device with { SelectionLabel = $"{device.Model} ({device.Serial})" }).ToArray();
            if (available.Length == 0)
            {
                ShowSettingsError(devices.Any(device => device.State == "unauthorized")
                    ? "Unlock Android and approve the USB debugging prompt, then try again."
                    : devices.Any(device => device.State == "offline")
                        ? "ADB reports the device offline. Reconnect the USB cable and try again."
                        : "No authorized ADB device. Choose Show Android APK to install manually.");
                return;
            }
            if (AndroidInstallRequiresDisconnect)
            {
                ShowSettingsError(AndroidInstallRequiresDisconnectMessage);
                return;
            }

            for (int index = 0; index < available.Length; index++)
            {
                var device = available[index];
                var version = await ReadInstalledAndroidVersionAsync(device.Serial);
                available[index] = device with { SelectionLabel = device.SelectionLabel +
                    (version.HasValue ? $" · build {version}" : " · app missing") };
            }
            var picker = new ComboBox { ItemsSource = available, SelectedIndex = available.Length == 1 ? 0 : -1 };
            setupOperation = "Choose an Android device";
            UpdateGlobalStatus();
            if (!ConfirmSetup("Install or update Android app",
                    $"Install the bundled addiDisplay {BundledAndroidVersion} APK (build {BundledAndroidVersionCode}). Installation can close addiDisplay on the chosen device.",
                    "Install via ADB", devicePicker: picker) || picker.SelectedItem is not AndroidDevice target) return;

            setupOperation = "Checking the installed Android app…";
            UpdateGlobalStatus();
            var installed = await ReadInstalledAndroidVersionAsync(target.Serial);
            if (closeRequested) return;
            if (AndroidInstallRequiresDisconnect)
            {
                ShowSettingsError(AndroidInstallRequiresDisconnectMessage);
                return;
            }
            if (installed > BundledAndroidVersionCode)
            {
                ShowSettingsError($"{target.Model} already has a newer addiDisplay build ({installed}). This bundle includes {BundledAndroidVersion}.");
                return;
            }

            setupOperation = "Installing addiDisplay on Android…";
            UpdateGlobalStatus();
            string result = await InstallBundledAndroidAsync(target.Serial, 60000);
            if (!result.Split('\n').Any(line => line.Trim() == "Success"))
                throw new InvalidOperationException(result.Trim());
            adbReportedSuccess = true;
            if (await ReadInstalledAndroidVersionAsync(target.Serial) != BundledAndroidVersionCode)
            {
                ShowSettingsError("ADB reported success. Check Settings > About in the Android app to verify the version.");
                return;
            }
            ShowToast($"addiDisplay {BundledAndroidVersion} installed on {target.Model}.");
        }
        catch (Exception error)
        {
            SessionLog.Write("Manual Android app install: " + error.Message);
            ShowSettingsError(adbReportedSuccess
                ? "ADB reported success. Reconnect the device or check Settings > About in the Android app to verify the version."
                : AndroidInstallError(error));
        }
        finally
        {
            setupOperation = null;
            busy = false;
            UpdateButtons();
        }
    }

    private static string AndroidInstallError(Exception error)
    {
        if (error is Win32Exception { NativeErrorCode: 2 or 3 })
            return "ADB was not found. Install Android Platform Tools, add adb to PATH, and reopen addiDisplay.";
        if (error is TimeoutException)
            return "ADB timed out. Check the Android screen for an installation prompt, then try again.";
        return error.Message switch
        {
            var message when message.Contains("INSTALL_FAILED_UPDATE_INCOMPATIBLE", StringComparison.OrdinalIgnoreCase)
                => "The installed Android app uses a different signing key. For a preview or debug build, note your settings before uninstalling it. Uninstalling removes local settings and pairings. Then install the release APK.",
            var message when message.Contains("INSTALL_FAILED_USER_RESTRICTED", StringComparison.OrdinalIgnoreCase)
                => "Android blocked the installation. Check the device’s USB installation permission and approve any prompt.",
            var message when message.Contains("unauthorized", StringComparison.OrdinalIgnoreCase)
                => "ADB authorization was lost. Unlock Android and approve the USB debugging prompt.",
            _ => "ADB could not install addiDisplay. Reconnect the device and check the session logs in Diagnostics for details."
        };
    }
}
