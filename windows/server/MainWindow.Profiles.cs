using System.Security.Cryptography;
using System.Text;
using System.Windows;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private string? automaticKey;
    private Action? firstDeviceOptions;
    private bool temporaryModesSupported;
    private DisplayPreferences? undo;
    private BenchmarkReport? report;
    private string? wifiReportDevice;
    private string NamedPrefix => SelectedMethod + ":named:";
    private string NamedKey => NamedPrefix + ProfileName.Text.Trim();
    private DisplayPreferences Preferences() => new(null, SelectedMode.Key, SelectedFps, ImageSettings: SelectedQuality,
        Encoder: SelectedEncoder == "auto" ? null : SelectedEncoder, Latency: SelectedLatency, Eco: EcoMode.IsChecked == true,
        Preset: QuickPreset.SelectedItem as string ?? "Custom", Placement: SelectedPlacement);

    private DisplayPreferences TransportDefault(string method) =>
        profiles.GetValueOrDefault(method) ?? new(null, "native", 60, ImageSettings:
            method == "wifi" ? StreamQuality.FromPreset("auto", true) : StreamQuality.Automatic);

    private void SelectDeviceProfile()
    {
        // USB interface paths can identify a port. Wi-Fi model names can collide.
        string? identity = SelectedDevice is { Available: true } device
            ? IsUsb ? device.UsbSerial?.ToUpperInvariant() : device.Serial : null;
        string? next = string.IsNullOrWhiteSpace(identity) ? null
            : SelectedMethod + ":device:" + Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(identity)));
        if (next == automaticKey)
        {
            if (next == null && SelectedDevice == null && !IsWifi) ResetProfileTools();
            return;
        }
        automaticKey = next;
        ResetProfileTools();
        ShowPreferences(next != null && profiles.TryGetValue(next, out var found) ? found : TransportDefault(SelectedMethod),
            IsWifi, true);
        if (next != null && firstDeviceOptions != null)
        {
            refreshing = true;
            firstDeviceOptions();
            refreshing = false;
            firstDeviceOptions = null;
        }
    }

    private void RefreshNamedProfiles(string name)
    {
        ProfileName.ItemsSource = profiles.Keys.Where(k => k.StartsWith(NamedPrefix, StringComparison.Ordinal))
            .Select(k => k[NamedPrefix.Length..]).Order(StringComparer.CurrentCultureIgnoreCase).ToArray();
        ProfileName.Text = name;
    }

    private void ResetProfileTools()
    {
        receiverMaxFps = 0;
        undo = null;
        RefreshNamedProfiles("");
        BenchmarkStatus.Text = "";
        wifiReportDevice = null;
        ShowReport(automaticKey == null ? null : settings.Benchmarks?.GetValueOrDefault(automaticKey));
    }

    private void StoreReport(string key, BenchmarkReport? value)
    {
        var reports = settings.Benchmarks ?? new();
        if (value == null) reports.Remove(key);
        else reports[key] = value;
        settings = settings with { Benchmarks = reports };
    }

    private void SaveNamed_Click(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        var name = ProfileName.Text.Trim();
        if (name.Length is 0 or > 40)
        {
            ShowToast("Enter a profile name with 1 to 40 characters.", true);
            return;
        }
        profiles[NamedKey] = Preferences();
        StoreReport(NamedKey, report);
        bool saved = SaveSettings();
        RefreshNamedProfiles(name);
        UpdateProfileTools();
        ShowToast(saved ? $"Saved {name} for {ConnectionMethodLabel}." : "Could not save the profile to disk.", !saved);
    }

    private void LoadNamed_Click(object sender, RoutedEventArgs e)
    {
        if (busy) return;
        if (!profiles.TryGetValue(NamedKey, out var profile))
        {
            ShowToast("Choose a saved profile.", true);
            return;
        }
        undo = Preferences();
        ShowPreferences(profile, IsWifi);
        ShowReport(settings.Benchmarks?.GetValueOrDefault(NamedKey));
        if (IsWifi) wifiReportDevice = wifiDeviceName;
        BenchmarkStatus.Text = "";
        SaveOfflineEdits();
        UpdateButtons();
        ShowToast(HasChanges && IsHostRunning ? "Profile loaded. Select Apply changes to restart." : "Profile loaded.");
    }

    private void RemoveNamed_Click(object sender, RoutedEventArgs e)
    {
        if (busy || !profiles.Remove(NamedKey)) return;
        StoreReport(NamedKey, null);
        bool saved = SaveSettings();
        RefreshNamedProfiles("");
        UpdateProfileTools();
        ShowToast(saved ? "Saved profile deleted. Display settings are unchanged." : "Could not remove the profile from disk.", !saved);
    }

    private void UpdateProfileTools()
    {
        bool testing = benchmarkCancellation != null;
        bool ready = connectionState == ConnectionState.Streaming && IsHostRunning && pipelineAvailable && temporaryModesSupported && rendered && !HasChanges && layoutDialog == null;
        BenchmarkButton.IsEnabled = !busy && ready;
        CancelBenchmark.Visibility = testing ? Visibility.Visible : Visibility.Collapsed;
        var best = report?.Best;
        ApplyBenchmark.Visibility = !testing && best != null ? Visibility.Visible : Visibility.Collapsed;
        bool current = best?.Mode == Preferences() && ready;
        ApplyBenchmark.Content = current ? "Already applied" : "Apply recommendation";
        ApplyBenchmark.IsEnabled = !busy && ready && !current;
        BenchmarkProgress.Visibility = testing ? Visibility.Visible : Visibility.Collapsed;
        UndoProfile.Visibility = undo != null ? Visibility.Visible : Visibility.Collapsed;
        UndoProfile.IsEnabled = !busy;
        ProfileName.IsEnabled = SaveNamed.IsEnabled = !busy;
        LoadNamed.IsEnabled = RemoveNamed.IsEnabled = !busy && ProfileName.Items.Count > 0;
        ProfileHint.Text = automaticKey != null
            ? $"Settings and results follow this {ConnectionMethodLabel} device. Type a name to save an additional copy."
            : $"Type a name to save settings and results for {ConnectionMethodLabel}. Load by name when switching devices.";
        BenchmarkHelp.Visibility = ready || testing ? Visibility.Collapsed : Visibility.Visible;
        BenchmarkHelp.Text =
            IsHostRunning && HasChanges ? "Apply pending display changes before testing." :
            "Connect a compatible receiver and wait for live feedback.";
    }

    private async void ApplyBenchmark_Click(object sender, RoutedEventArgs e)
    {
        if (busy || report?.Best is not { } best || !ApplyBenchmark.IsEnabled) return;
        undo = Preferences();
        ShowPreferences(best.Mode, IsWifi);
        await RunConnectionAsync(replace: true);
    }

    private async void UndoProfile_Click(object sender, RoutedEventArgs e)
    {
        if (busy || undo == null) return;
        ShowPreferences(undo, IsWifi);
        undo = null;
        if (IsHostRunning && HasChanges) await RunConnectionAsync(replace: true);
        else { SaveOfflineEdits(); UpdateButtons(); }
    }
}
