using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Text.RegularExpressions;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Threading;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private enum DriverState { Unchecked, Checking, Installed, NotInstalled, UpdateAvailable, Error, Unavailable }
    private sealed record DriverStatus(DriverState State, string Detail, Version? Package = null)
    {
        public string Label => State switch
        {
            DriverState.NotInstalled => "Not installed",
            DriverState.UpdateAvailable => "Update available",
            DriverState.Unchecked => "Not checked",
            _ => State.ToString()
        };
        public string Tone => State switch
        {
            DriverState.Installed => "Success",
            DriverState.Error => "Error",
            DriverState.NotInstalled or DriverState.UpdateAvailable or DriverState.Unavailable => "Warning",
            _ => "Muted"
        };
    }

    private DriverStatus displayDriver = new(DriverState.Unchecked, "Creates the virtual display in Windows.");
    private bool refreshingSettings, confirmingSetup;
    private string? setupOperation;
    private DispatcherTimer? toastTimer;
    private bool pairingCredentialsSaved;

    private async Task RefreshSettingsAsync()
    {
        if (refreshingSettings || busy) return;
        refreshingSettings = true;
        try
        {
            displayDriver = displayDriver with { State = DriverState.Checking };
            UpdateButtons();
            displayDriver = await CheckDisplayDriverAsync();
        }
        finally
        {
            refreshingSettings = false;
            if (!closing) UpdateButtons();
        }
        if (!usbStateKnown && !busy && !checkingDevices)
        {
            await RefreshUsbStateAsync();
            if (!closing) UpdateButtons();
        }
    }

    private async Task<DriverStatus> CheckDisplayDriverAsync()
    {
        const string inf = "AddiDisplay.inf";
        var packageTask = ReadDriverPackageAsync("Display", inf);
        string? output = null;
        try
        {
            var hostStatus = await RunAsync(HostExecutable(), ["--display-status"]);
            if (hostStatus.Code == 0) output = hostStatus.Output.Trim();
        }
        catch (Exception error) { SessionLog.Write("Driver interface check: " + error.Message); }
        var package = await packageTask;
        if (output == "ready")
        {
            Version? bundled = ReadBundledVersion(Path.Combine(root, "driver", inf));
            bool update = bundled != null && package.Version != null && bundled > package.Version;
            string detail = update ? $"The bundle contains driver {bundled}." : "Windows exposes the driver interface.";
            return new(update ? DriverState.UpdateAvailable : DriverState.Installed, detail, package.Version);
        }
        if (output == "unavailable")
        {
            if (package.Found) return new(DriverState.Error, "The driver package is in Windows, but its interface is unavailable.", package.Version);
            if (package.Checked) return new(DriverState.NotInstalled, "Windows does not have the addiDisplay driver package.");
        }
        return new(DriverState.Unavailable, "The driver interface could not be checked. Check the complete Windows bundle and session logs.", package.Version);
    }

    private static async Task<(bool Checked, bool Found, Version? Version)> ReadDriverPackageAsync(string driverClass, string inf)
    {
        try
        {
            var result = await RunAsync("pnputil.exe", ["/enum-drivers", "/class", driverClass]);
            if (result.Code != 0) return default;
            return ParseDriverPackages(result.Output, inf);
        }
        catch (Exception error)
        {
            SessionLog.Write("Driver store check: " + error.Message);
            return default;
        }
    }

    private static (bool Checked, bool Found, Version? Version) ParseDriverPackages(string output, string inf)
    {
        // Match the INF filename and numeric version without depending on localized column labels.
        bool found = false;
        Version? newest = null;
        foreach (string entry in Regex.Split(output, @"\r?\n[ \t]*\r?\n"))
        {
            if (!Regex.IsMatch(entry, $@":\s*{Regex.Escape(inf)}[ \t]*\r?$", RegexOptions.IgnoreCase | RegexOptions.Multiline)) continue;
            found = true;
            var match = Regex.Match(entry, @"[ \t](\d+\.\d+\.\d+\.\d+)[ \t]*\r?$", RegexOptions.Multiline);
            if (Version.TryParse(match.Groups[1].Value, out var version) && (newest == null || version > newest)) newest = version;
        }
        return (true, found, newest);
    }

    private static Version? ReadBundledVersion(string file)
    {
        try
        {
            foreach (string line in File.ReadLines(file))
            {
                var match = Regex.Match(line, @"^\s*DriverVer\s*=\s*[^,]+,\s*([\d.]+)", RegexOptions.IgnoreCase);
                if (match.Success && Version.TryParse(match.Groups[1].Value, out var version)) return version;
            }
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        return null;
    }

    private void UpdateSettingsControls()
    {
        bool streaming = connectionState == ConnectionState.Streaming;
        UsbServerToggle.IsEnabled = !busy && usbStateKnown;
        UsbServerToggle.IsChecked = usbStateKnown && usbEnabled;
        UsbServiceStatus.Text = !usbStateKnown ? "Status unavailable" : usbEnabled ? "Enabled" : "Disabled";
        UsbServiceStatus.SetResourceReference(TextBlock.ForegroundProperty, usbStateKnown && usbEnabled ? "Success" : "Muted");
        UsbRepairButton.IsEnabled = !busy;
        InstallAndroidButton.IsEnabled = !busy && !AndroidInstallRequiresDisconnect;
        InstallAndroidButton.ToolTip = AndroidInstallRequiresDisconnect
            ? AndroidInstallRequiresDisconnectMessage : null;
        WifiSetupButton.IsEnabled = !busy && (!streaming || IsWifi);
        WifiSetupButton.ToolTip = streaming && !IsWifi ? "Disconnect the current stream to switch to Wi-Fi." : null;
        WifiResetButton.IsEnabled = !busy && pairingCredentialsSaved;
        WifiPairingStatus.Text = IsWifi && !string.IsNullOrWhiteSpace(wifiDeviceName) ? $"Connected to {wifiDeviceName}"
            : pairingCredentialsSaved ? "Pairing credentials saved" : "No pairing credentials saved";
        WindowsDriverStatus.Text = displayDriver.Label;
        WindowsDriverStatus.SetResourceReference(TextBlock.ForegroundProperty, displayDriver.Tone);
        WindowsDriverDetail.Text = DriverDetails(displayDriver);
        InstallDriverLabel.Text = DriverAction(displayDriver, "driver");
        InstallDriverButton.IsEnabled = !busy && !refreshingSettings;
        AutomationProperties.SetName(InstallDriverButton, InstallDriverLabel.Text);
        NativeTouch.IsEnabled = TouchQuick.IsEnabled = !busy;
        NativeTouch.IsChecked = TouchQuick.IsChecked = settings.NativeTouch;
        TouchMethod.IsEnabled = !busy && settings.NativeTouch;
        TouchOptions.Visibility = settings.NativeTouch ? Visibility.Visible : Visibility.Collapsed;
        TouchMethodDetail.Text = settings.UsesPointer ? "Use one finger to click and drag with the mouse pointer."
            : "Send multitouch to the Windows desktop.";
    }

    private static string DriverDetails(DriverStatus status) =>
        status.Package is Version version ? $"{status.Detail} Driver store version {version}." : status.Detail;

    private static string DriverAction(DriverStatus status, string name) => status.State switch
    {
        DriverState.Installed or DriverState.Error => $"Repair {name}",
        DriverState.UpdateAvailable => $"Update {name}",
        DriverState.NotInstalled => $"Install {name}",
        _ => $"Install or repair {name}"
    };

    private Window CreateConfirmationWindow(string title, double width)
    {
        var dialog = new Window
        {
            Owner = this, Title = title, Width = width, SizeToContent = SizeToContent.Height,
            WindowStartupLocation = WindowStartupLocation.CenterOwner, ResizeMode = ResizeMode.NoResize,
            ShowInTaskbar = false, Icon = Icon
        };
        dialog.Resources.MergedDictionaries.Add(Resources.MergedDictionaries[0]);
        dialog.Style = (Style)FindResource(typeof(Window));
        dialog.SetResourceReference(BackgroundProperty, "Card");
        dialog.SourceInitialized += (_, _) => ApplyCaption(dialog);
        return dialog;
    }

    private bool ConfirmSetup(string title, string description, string action, bool danger = false, ComboBox? devicePicker = null)
    {
        var dialog = CreateConfirmationWindow(title, 440);
        var body = new StackPanel { Margin = new Thickness(24) };
        body.Children.Add(new TextBlock { Text = description, TextWrapping = TextWrapping.Wrap });
        if (devicePicker != null)
        {
            body.Children.Add(new Label
            {
                Content = "_Android device", Target = devicePicker, Margin = new Thickness(0, 12, 0, 0),
                Style = (Style)FindResource("FieldLabel")
            });
            body.Children.Add(devicePicker);
        }
        var actions = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 20, 0, 0) };
        var cancel = new Button { Content = "Cancel", IsCancel = true, Margin = new Thickness(0, 0, 8, 0) };
        var accept = new Button { Content = action, IsDefault = true, Tag = danger ? "Disconnect" : null };
        accept.Style = (Style)FindResource(danger ? "ConnectionStopButton" : "PrimaryButton");
        if (devicePicker != null)
        {
            accept.IsEnabled = devicePicker.SelectedItem != null;
            devicePicker.SelectionChanged += (_, _) => accept.IsEnabled = devicePicker.SelectedItem != null;
        }
        accept.Click += (_, _) => dialog.DialogResult = true;
        actions.Children.Add(cancel);
        actions.Children.Add(accept);
        body.Children.Add(actions);
        dialog.Content = body;
        dialog.Loaded += (_, _) => cancel.Focus();

        confirmingSetup = true;
        try { return dialog.ShowDialog() == true; }
        finally { confirmingSetup = false; }
    }

    private void ShowSettingsError(string message)
    {
        SettingsFeedback.Text = message;
        SettingsFeedback.Visibility = Visibility.Visible;
        SettingsFeedback.SetResourceReference(TextBlock.ForegroundProperty, "Error");
        if (SettingsPage.Visibility == Visibility.Visible) SettingsFeedback.BringIntoView();
    }

    private void ShowToast(string message, bool error = false)
    {
        if (toastTimer == null)
        {
            toastTimer = new DispatcherTimer { Interval = TimeSpan.FromSeconds(4) };
            toastTimer.Tick += (_, _) =>
            {
                toastTimer.Stop();
                Toast.Visibility = Visibility.Collapsed;
            };
        }
        toastTimer.Stop();
        ToastMessage.Text = message;
        ToastMessage.SetResourceReference(TextBlock.ForegroundProperty, error ? "Error" : "Success");
        Toast.Visibility = Visibility.Visible;
        FadeIn(Toast, 0.5, 150);
        toastTimer.Start();
    }

    private void OpenWifiSetup_Click(object sender, RoutedEventArgs e)
    {
        if (busy || (connectionState == ConnectionState.Streaming && !IsWifi)) return;
        DashboardNav.IsChecked = true;
        Transport.SelectedIndex = Array.IndexOf(Methods, "wifi");
    }
}
