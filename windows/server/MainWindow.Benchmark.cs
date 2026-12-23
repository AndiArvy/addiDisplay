using System.IO;
using System.Text.Json;
using System.Windows;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private bool pipelineAvailable;
    private StreamBenchmark? trial;
    private CancellationTokenSource? benchmarkCancellation;

    private void ShowReport(BenchmarkReport? value)
    {
        if (value != null && (value.Results == null || value.Results.Any(r =>
                r?.Mode?.ImageSettings == null || !FrameRates.Contains(r.Mode.Fps) ||
                !AutoModes.Any(m => m.Key == r.Mode.Resolution) || !LatencyOptions.Any(l => l.Key == r.Mode.Latency))))
            value = null;
        report = value;
        BenchmarkButton.Content = value == null ? "Run benchmark" : "Retest";
        BenchmarkSummary.Text = value == null ? "" : value.Best is { } best
            ? $"Recommended · {best.ModeLabel}"
            : "Keep your current settings. No stable mode found.";
        BenchmarkDetails.Visibility = BenchmarkSummary.Visibility = value == null ? Visibility.Collapsed : Visibility.Visible;
        BenchmarkDetails.IsExpanded = false;
        BenchmarkFailures.Text = "";
        BenchmarkTime.Text = value == null ? "" : $"Tested {value.Time.LocalDateTime:g}";
        BenchmarkRows.ItemsSource = value?.Results.OrderByDescending(r => r == value.Best).Select(r => new {
            Mode = r.ModeLabel, Rate = $"{r.Rendered:F1} FPS rendered",
            Verdict = r.Rejection switch {
                null => "Stable",
                "below 95% of target" => "Below target",
                "p99 over two frames" => "Uneven timing",
                _ => "Too many dropped or late frames"
            },
            Details = new ReportMetric[] {
                new("Settings", r.SettingsLabel),
                new("Worst p99", $"{r.P99Ms:F1} ms"),
                new("Render round trip", $"{r.RoundTripMs:F1} ms"),
                new("Drops / long intervals", $"{r.Drops:F0} / {r.Missed:F0}")
            }
        }).ToArray();
    }

    private void CancelBenchmark_Click(object sender, RoutedEventArgs e) => benchmarkCancellation?.Cancel();

    private async Task<AndroidDevice?> BenchmarkDeviceAsync()
    {
        if (!IsUsb) return SelectedDevice;
        // The bootstrap path disappears after Android switches into accessory mode.
        var listing = await RunAsync(HostExecutable(), ["--usb-list"]);
        var devices = listing.Code == 0 ? JsonSerializer.Deserialize<UsbDevice[]>(listing.Output) : null;
        var serial = SelectedDevice?.UsbSerial;
        var matches = devices?.Where(d => d.Accessory && (string.IsNullOrWhiteSpace(serial)
            ? devices.Length == 1 : string.Equals(d.Serial, serial, StringComparison.OrdinalIgnoreCase))).ToArray();
        if (matches is not [var device])
            throw new InvalidOperationException("Reconnect the selected accessory. Disconnect other USB devices if its identity is ambiguous.");
        return new(device.Path, "usb", device.Name) { UsbSerial = device.Serial };
    }

    private async void Benchmark_Click(object sender, RoutedEventArgs e)
    {
        if (busy || !pipelineAvailable || !BenchmarkButton.IsEnabled) return;
        var original = Preferences();
        var candidates = StreamBenchmark.Candidates(original.Fps == 0 ? original with { Fps = activeFps } : original, encoderStatus?.Backend == "NVENC")
            .Where(c => availableRates.Contains(c.Fps))
            .DistinctBy(c => c with { Preset = "Custom" }).ToArray();
        var results = new List<BenchmarkResult>();
        var failures = new List<string>();
        var wifiName = wifiDeviceName;
        using var cancellation = new CancellationTokenSource();
        using var deadline = CancellationTokenSource.CreateLinkedTokenSource(cancellation.Token);
        deadline.CancelAfter(TimeSpan.FromMinutes(1));
        benchmarkCancellation = cancellation;
        busy = true;
        connectionRevision++;
        UpdateButtons();
        AndroidDevice? device = null;
        bool interrupted = false;
        try
        {
            device = await BenchmarkDeviceAsync();
            deadline.Token.ThrowIfCancellationRequested();
            interrupted = true;
            await StopCoreAsync();
            foreach (var candidate in candidates)
            {
                deadline.Token.ThrowIfCancellationRequested();
                var label = $"{candidate.Resolution} {candidate.Fps}";
                BenchmarkStatus.Text = $"Testing {label} · {results.Count + failures.Count + 1} of {candidates.Length}";
                BenchmarkProgress.Value = 0;
                trial = new StreamBenchmark(candidate);
                try
                {
                    await StartHostAsync(device);
                    var result = await trial.Completion.Task.WaitAsync(TimeSpan.FromSeconds(14), deadline.Token);
                    if (IsWifi && wifiDeviceName != wifiName)
                        throw new IOException("Wi-Fi receiver changed during the test.");
                    results.Add(result);
                }
                catch (Exception error) when (error is TimeoutException or InvalidOperationException)
                {
                    failures.Add(label + " · " + (error is TimeoutException ? "No complete sample in time." : error.Message));
                }
                finally
                {
                    await StopCoreAsync();
                    trial = null;
                }
            }
            cancellation.Token.ThrowIfCancellationRequested();
            if (results.Count >= 2)
            {
                ShowReport(new(DateTimeOffset.Now, results.ToArray()));
                if (IsWifi) wifiReportDevice = wifiName;
                BenchmarkStatus.Text = $"Compared {results.Count} modes. Your settings are unchanged.";
                if (automaticKey != null)
                {
                    StoreReport(automaticKey, report);
                    if (!SaveSettings()) BenchmarkStatus.Text += " Could not save results to disk.";
                }
                else BenchmarkStatus.Text += " Save a named profile to keep these results.";
            }
            else BenchmarkStatus.Text = "Not enough complete modes to compare. Previous results are unchanged.";
            if (failures.Count > 0)
            {
                BenchmarkStatus.Text += $" Incomplete tests: {failures.Count}.";
                BenchmarkFailures.Text = string.Join("\n", failures);
                BenchmarkDetails.Visibility = Visibility.Visible;
            }
        }
        catch (OperationCanceledException)
        {
            BenchmarkStatus.Text = cancellation.IsCancellationRequested ? "Test canceled." : "Test timed out. Check Android and retest.";
        }
        catch (Exception error)
        {
            BenchmarkStatus.Text = "Test stopped. " + error.Message;
            SessionLog.Write("Benchmark: " + error.Message);
        }
        finally
        {
            trial = null;
            benchmarkCancellation = null;
            if (interrupted && !closeRequested)
            {
                try
                {
                    await StopCoreAsync();
                    await StartHostAsync(device);
                }
                catch (Exception error)
                {
                    restartHost = true;
                    ReportConnectionFailure(error);
                }
            }
            busy = false;
            UpdateButtons();
        }
    }

    private string Advice(string? cause, string finding, string line)
    {
        if (ReadMetric(line, "thermal=") is >= 3)
            return "Android reports high temperature. Pause streaming or choose 60 FPS.";
        string hint = cause switch
        {
            "cause=copy" when encoderStatus is { Backend: "NVENC", Preset: "P3" } => "Compare NVENC P1 or lower the frame rate.",
            "cause=copy" or "cause=encoding" => "Try Half resolution or a faster HEVC encoder.",
            "cause=capture" => "Check desktop motion and close other capture tools.",
            "cause=transport" when IsWifi => "Enable automatic bitrate or reduce the bandwidth limit.",
            "cause=transport" => "Try a direct USB port or reduce the bandwidth limit.",
            "cause=backlog" or "cause=decoding" => "Reduce resolution or select 60 FPS to ease decoder load.",
            "cause=presentation" or "cause=uneven" => "Try Adaptive timing and check the Android refresh rate.",
            "cause=static" or "cause=idle" => "Move a window to check active delivery.",
            "cause=ok" when ReadMetric(line, "repeated_millifps=") > activeFps * 200 =>
                "More than 20% of the target rate consists of repeated frames. Check unique capture FPS.",
            _ => ""
        };
        return hint.Length == 0 ? finding : $"{finding}. {hint}";
    }
}
