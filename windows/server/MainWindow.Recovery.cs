using System.Diagnostics;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private bool rendered, recoveryScheduled, retriedWorking;
    private int failures;
    private long firstFrameDeadline, lastPositiveFeedback;
    private DisplayPreferences? launched;
    private bool autoTrayApplied;
    private Window? layoutDialog;
    private string? recentFailure;
    private bool waitingForUsbHello, compatibilitySession;

    public static bool NeedsNewReceiver(DisplayPreferences mode) =>
        mode.Resolution is not ("native" or "half" or "quarter") || mode.Fps is not (60 or 90 or 120);

    public static DisplayPreferences CompatibilityMode(DisplayPreferences requested) =>
        requested with { Preset = "Custom", Resolution = "native", Fps = 60 };

    private async void TryNative_Click(object sender, RoutedEventArgs e)
    {
        if (busy || trial != null) return;
        ResetRecovery();
        paused = false;
        await RunConnectionAsync(replace: true, compatibility: true);
    }

    private static string? UsbRecoveryHint(string? reason) => reason switch
    {
        "usb-switch" => "Windows did not detect the accessory. Reconnect the data cable and select File transfer on Android.",
        "usb-handshake" => "Windows detected the accessory. Unlock Android, open addiDisplay and allow USB access if prompted.",
        _ => null
    };
    private string WorkingKey => automaticKey ?? SelectedMethod;
    private DisplayPreferences? LastWorking => settings.Working?.GetValueOrDefault(WorkingKey);
    private DisplayPreferences ActivePreferences() => new(null, activeResolution ?? "native", automaticRate ? 0 : activeFps,
        ImageSettings: activeImageSettings, Encoder: activeEncoder == "auto" ? null : activeEncoder,
        Latency: activeLatency, Eco: activeEco, Preset: activePreset, Placement: activePlacement);

    private void SaveOfflineEdits()
    {
        if (IsHostRunning || LastWorking != null) return;
        StoreSelection(Preferences() with { Placement = "right" });
        SaveSettings();
    }

    private DisplayPreferences? sessionControls;

    private void ReadSessionControls(string line)
    {
        sessionControls = null;
        int Field(string name) => (int)(ReadMetric(line, name + "=") ?? -1);
        int preset = Field("preset"), timing = Field("timing"), quality = Field("quality");
        int cap = Field("cap"), manual = Field("manual"), eco = Field("eco");
        if ((uint)preset >= Presets.Length || (uint)timing >= LatencyOptions.Length ||
            (uint)quality >= StreamQuality.Modes.Length || cap is < 3 or > 120 ||
            manual is < 3 or > 120 || eco is < 0 or > 1) return;
        var current = launched ?? ActivePreferences();
        sessionControls = current with {
            Preset = Presets[preset], Latency = LatencyOptions[timing].Key, Eco = eco == 1,
            ImageSettings = current.ImageSettings! with {
                Mode = StreamQuality.Modes[quality], MaxBandwidth = cap, Manual = manual
            }
        };
    }

    private void ResolveSession(ModeChoice? mode, int width, int height, int fps, bool pending)
    {
        var next = launched ?? ActivePreferences();
        if (sessionControls != null)
        {
            next = sessionControls;
            sessionControls = null;
        }
        else
        {
            if (androidPreset > 0 && androidPreset < Presets.Length)
                next = PresetOptions(next, Presets[androidPreset]);
            if ((mode != null && mode.Key != next.Resolution) || (!automaticRate && fps != next.Fps && androidPreset == 0))
                next = next with { Preset = "Custom" };
            if (androidPreset != 0 && launched?.ImageSettings?.Mode == "custom")
                next = next with { ImageSettings = next.ImageSettings! with { MaxBandwidth = StreamQuality.MaxBandwidthLimit } };
        }
        activePreset = next.Preset;
        activeLatency = next.Latency;
        activeEco = next.Eco;
        activeResolution = mode?.Key ?? next.Resolution;
        activeFps = fps;
        activeImageSettings = next.ImageSettings!.Resolve(width);
        streamingSize = $"{width} × {height}";
        if (!pending && !compatibilitySession) ShowPreferences(ActivePreferences(), IsWifi);
    }

    private void ConfirmRender(Process owner)
    {
        rendered = true;
        firstFrameDeadline = 0;
        ResetRecovery();
        Status.Text = "First frame displayed. Drag a window onto your Android display.";
        if (activePlacement != (LastWorking?.Placement ?? "right"))
        {
            RestoreFromTray();
            if (!KeepLayout(owner) || host != owner || owner.HasExited || !rendered)
            {
                // The modal dialog pumps host events. Retire this attempt before
                // queued feedback can confirm the rejected position again.
                rendered = false;
                firstFrameDeadline = 0;
                var previous = LastWorking ?? ActivePreferences() with { Placement = "right" };
                ShowPreferences(previous, IsWifi);
                undo = null;
                restartHost = true;
                Status.Text = "Restoring the previous desktop layout…";
                return;
            }
        }
        if (compatibilitySession)
        {
            Status.Text = "Temporary connection. Your saved mode is unchanged. Update Android from Settings before applying it.";
            return;
        }
        var confirmed = ActivePreferences();
        var working = settings.Working ?? new();
        working[WorkingKey] = confirmed;
        settings = settings with { Working = working, SetupComplete = true };
        StoreSelection(confirmed);
        if (!SaveSettings()) ShowToast("Could not save the working profile.", true);
        if (GuideMethod.SelectedIndex == Transport.SelectedIndex)
        {
            for (int i = 0; i < guideChecks.Count; i++)
                guideChecks[i] = guideChecks[i].Key switch
                {
                    "client" => ClientCheck(SelectedMethod),
                    "stream" => StreamCheck(SelectedMethod),
                    "virtualDisplay" => VirtualDisplayCheck(SelectedMethod),
                    _ => guideChecks[i]
                };
        }
        if (settings.AutoTray && !autoTrayApplied && !closeRequested)
        {
            MoveToTray();
            autoTrayApplied = true;
        }
    }

    private bool KeepLayout(Process owner)
    {
        var dialog = layoutDialog = CreateConfirmationWindow("Keep display position?", 430);
        var body = new StackPanel { Margin = new Thickness(24) };
        var countdown = new TextBlock { TextWrapping = TextWrapping.Wrap };
        var keep = new Button { Content = "Keep changes", Style = (Style)FindResource("PrimaryButton") };
        var revert = new Button { Content = "Revert", IsCancel = true, Margin = new Thickness(10, 0, 0, 0) };
        keep.Click += (_, _) => dialog.DialogResult = true;
        body.Children.Add(countdown);
        body.Children.Add(new WrapPanel { Margin = new Thickness(0, 16, 0, 0), Children = { keep, revert } });
        dialog.Content = body;
        long deadline = Environment.TickCount64 + 15000;
        var timer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(250) };
        void Tick()
        {
            long left = (deadline - Environment.TickCount64 + 999) / 1000;
            if (left <= 0 || host != owner || owner.HasExited || !rendered || closeRequested)
                dialog.Close();
            else countdown.Text = $"Extended {activePlacement}. Reverting in {left} seconds.";
        }
        timer.Tick += (_, _) => Tick();
        dialog.Loaded += (_, _) => Tick();
        timer.Start();
        try { return dialog.ShowDialog() == true && Environment.TickCount64 < deadline; }
        finally { timer.Stop(); layoutDialog = null; }
    }

    private void ResetRecovery()
    {
        failures = 0;
        recoveryScheduled = retriedWorking = false;
        retryAfter = 0;
    }

    private void ScheduleRecovery(string reason)
    {
        if (paused || recoveryScheduled || closeRequested) return;
        recentFailure = reason;
        rendered = false;
        firstFrameDeadline = 0;
        recoveryScheduled = true;
        retryAfter = Environment.TickCount64 + 1000 * (1 << Math.Min(failures++, 3));
    }

    private async Task<bool> CheckRecoveryAsync()
    {
        if (host is { HasExited: true } && !restartHost) ScheduleRecovery("host-exit");
        if (firstFrameDeadline > 0 && Environment.TickCount64 >= firstFrameDeadline)
            ScheduleRecovery(waitingForUsbHello ? "usb-handshake" : "first-frame-timeout");
        if (!recoveryScheduled) return false;
        var usbHint = UsbRecoveryHint(recentFailure);
        bool restore = usbHint == null && LastWorking is { } last && last != ActivePreferences() && !retriedWorking;
        bool stop = failures >= 4 || retriedWorking;
        if (stop)
        {
            paused = true;
            recoveryScheduled = false;
            await RunConnectionAsync();
            SetConnection(ConnectionState.Error);
            Status.Text = "Automatic retries stopped. " + (usbHint ?? "Check the cable and Android permission, then retry or choose Half at 60 FPS.");
            RestoreFromTray();
            UpdateButtons();
            return true;
        }
        SetConnection(ConnectionState.Error);
        Status.Text = restore ? "Retrying the last working mode once…" :
            $"Retry {failures} of 3. " + (usbHint ?? "Check the cable and allow USB accessory access.");
        UpdateButtons();
        if (Environment.TickCount64 < retryAfter) return true;
        recoveryScheduled = false;
        if (restore)
        {
            retriedWorking = true;
            ShowPreferences(LastWorking!, IsWifi);
        }
        await RunConnectionAsync(replace: true);
        return true;
    }
}
