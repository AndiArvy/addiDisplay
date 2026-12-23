using System.Diagnostics;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using Shape = System.Windows.Shapes.Shape;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private sealed record ReportMetric(string Label, string Value);
    private long telemetryStart = Stopwatch.GetTimestamp();
    private double? telemetryClockOffset;
    private long? lastRenderedSample;
    private double? lastRenderRate;
    private double activeSeconds, renderedFrames, freshFrames, peakGap, longIntervals, totalDrops;
    private int activeWindows;
    private object? previousSummary;
    private object SessionMetrics() => new { activeWindows, activeSeconds, renderedFrames, freshFrames, peakGap, longIntervals, totalDrops };

    private void UpdateStreamMetrics(string line)
    {
        var sent = ReadMetric(line, "recent_fps=") ?? ReadMetric(line, "avg_fps=");
        var captured = ReadMetric(line, "recent_capture_fps=") ?? ReadMetric(line, "captured_fps=");
        var encode = ReadMetric(line, "encode_ms=");
        var bandwidth = ReadMetric(line, "recent_mbps=") ?? ReadMetric(line, "Mbps=");
        if (sent == null && captured == null && encode == null && bandwidth == null) return;

        double arrival = Stopwatch.GetElapsedTime(telemetryStart).TotalSeconds;
        var hostTime = ReadMetric(line, "sample_s=");
        if (hostTime is double sampleTime) telemetryClockOffset ??= sampleTime - arrival;
        double time = hostTime ?? arrival + telemetryClockOffset.GetValueOrDefault();

        ActualFps.Text = DisplayMetric(sent, "F0");
        CapturedFps.Text = DisplayMetric(captured, "F0");
        VideoMbps.Text = DisplayMetric(bandwidth, "F1");
        string Metric(string key, string format = "F1") => DisplayMetric(ReadMetric(line, key), format);
        PipelineStats.ItemsSource = new ReportMetric[] {
            new("Encode latency", $"{DisplayMetric(encode, "F1")} ms"),
            new("Send / copy", $"{Metric("send_ms=")} / {Metric("copy_ms=")} ms"),
            new("Repeated frames", $"{Metric("repeated_fps=")} FPS"),
            new("PC drops", Metric("dropped_raw=", "F0"))
        };
        FpsGraph.Append(time, sent);
        BandwidthGraph.Append(time, bandwidth);
        UpdatePerformanceStatus();
    }

    private static string DisplayMetric(double? value, string format) => value?.ToString(format, CultureInfo.CurrentCulture) ?? "—";

    private void UpdatePresentationMetrics(string line)
    {
        int preset = (int)(ReadMetric(line, "latency=") ?? -1);
        if (preset < 0 || preset >= LatencyOptions.Length) return;
        // A zero round trip means the receiver had no new matched render timestamp.
        double? latency = ReadMetric(line, "render_roundtrip_us=") / 1000;
        if (latency is not (> 0 and <= 10_000)) latency = null;
        RenderLatency.Text = DisplayMetric(latency, "F1");
        double time = ReadMetric(line, "elapsed_us=") / 1_000_000 ?? Stopwatch.GetElapsedTime(telemetryStart).TotalSeconds;
        LatencyGraph.Append(time, latency);
        UpdatePerformanceStatus();
        string Milliseconds(string key) => ReadMetric(line, key) is double us && us > 0 ? (us / 1000).ToString("F1") : "—";
        PresentationStats.Text = LatencyOptions[preset].Label;
        var timing = new List<ReportMetric> {
            new("Render round trip", $"{RenderLatency.Text} ms"),
            new("Android drops", DisplayMetric(ReadMetric(line, "drops="), "F0"))
        };
        var frames = new List<ReportMetric> {
            new("Scheduling lead", $"{Milliseconds("lead_us=")} ms"),
            new("Frame p95 / p99", $"{Milliseconds("p95_us=")} / {Milliseconds("p99_us=")} ms")
        };
        if (ReadMetric(line, "window_us=") is not > 0)
        {
            TimingRows.ItemsSource = timing;
            FrameRows.ItemsSource = frames;
            StreamAdvice.Text = "Update the receiver for stage diagnostics and benchmarking.";
            return;
        }
        pipelineAvailable = true;

        var cause = line.Split(' ').FirstOrDefault(field => field.StartsWith("cause=", StringComparison.Ordinal));
        string finding = cause switch
        {
            "cause=startup" => "Starting stream",
            "cause=idle" => "Eco idle",
            "cause=static" => "Static desktop",
            "cause=ok" => "Steady delivery",
            "cause=uneven" => "Uneven frame intervals",
            "cause=backlog" => "Deep decoder queue",
            "cause=capture" => "Likely capture delay",
            "cause=copy" => "Likely GPU copy delay",
            "cause=encoding" => "Likely encoder delay",
            "cause=transport" => $"Likely {ConnectionMethodLabel} delay",
            "cause=decoding" => "Likely decoder delay",
            "cause=presentation" => "Likely presentation delay",
            _ => "Cause unknown"
        };
        StreamAdvice.Text = Advice(cause, finding, line);
        UpdateSessionReport(line, cause);
        lastRenderRate = null;
        string Number(string key) => DisplayMetric(ReadMetric(line, key), "F0");
        string Scaled(string key) => DisplayMetric(ReadMetric(line, key) / 1000, "F1");
        PresentationStats.Text = $"{finding} · {LatencyOptions[preset].Label}";
        timing.Add(new("Longest gap", $"{Scaled("max_gap_us=")} ms"));
        timing.Add(new("Long intervals", Number("new_missed=")));
        timing.Add(new("New drops", $"PC {Number("host_drops=")} · Android {Number("android_drops=")}"));
        frames.Add(new("First render / decoder setup", $"{Milliseconds("first_render_us=")} / {Milliseconds("decoder_start_us=")} ms"));
        frames.Add(new("Fresh / sent", $"{Scaled("fresh_millifps=")} / {Scaled("sent_millifps=")} FPS"));
        frames.Add(new("GPU copy mean / peak", $"{Scaled("copy_us=")} / {Scaled("peak_copy_us=")} ms"));
        frames.Add(new("Peak encode / send", $"{Scaled("peak_encode_us=")} / {Scaled("peak_send_us=")} ms"));
        frames.Add(new("Arrival lag", $"{Number("arrival_ms=")} ms"));
        frames.Add(new("Decoder queue", $"{Number("queue_frames=")} frames · {Scaled("queue_age_us=")} ms"));
        frames.Add(new("Decode to render", $"{Milliseconds("decode_to_render_us=")} ms"));
        TimingRows.ItemsSource = timing;
        FrameRows.ItemsSource = frames;
    }

    private void UpdateSessionReport(string line, string? cause)
    {
        // Weight rates by their observation periods. Exclude idle and startup
        // windows rather than treating desktop repeats as captured motion.
        if (cause is null or "cause=idle" or "cause=static" or "cause=startup" ||
            ReadMetric(line, "window_us=") / 1_000_000 is not double seconds ||
            ReadMetric(line, "fresh_millifps=") is not double fresh || lastRenderRate is not double rendered)
            return;
        activeSeconds += seconds;
        renderedFrames += rendered * seconds;
        freshFrames += fresh / 1000 * seconds;
        peakGap = Math.Max(peakGap, ReadMetric(line, "max_gap_us=").GetValueOrDefault() / 1000);
        longIntervals += ReadMetric(line, "new_missed=").GetValueOrDefault();
        totalDrops += ReadMetric(line, "host_drops=").GetValueOrDefault() + ReadMetric(line, "android_drops=").GetValueOrDefault();
        SessionSummary.Visibility = System.Windows.Visibility.Visible;
        SessionSummary.Header = "Session report";
        ++activeWindows;
        SessionSummaryText.Text = $"{renderedFrames / activeSeconds:F1} FPS rendered · {totalDrops:F0} drops";
        string mode = streamingSize == null ? ConnectionMethodLabel : $"{ConnectionMethodLabel} · {streamingSize}";
        SessionMode.Text = $"{mode} · {activeFps} FPS target";
        SessionRows.ItemsSource = new ReportMetric[] {
            new("Active sample", $"{activeSeconds:F1} s"),
            new("Average fresh frames", $"{freshFrames / activeSeconds:F1} FPS"),
            new("Longest gap", $"{peakGap:F1} ms"),
            new("Long intervals", $"{longIntervals:F0}")
        };
    }

    internal static double? ReadMetric(string line, string key)
    {
        int marker = line.IndexOf(" " + key, StringComparison.Ordinal);
        if (marker < 0) return null;
        var value = line.AsSpan(marker + 1 + key.Length);
        int end = value.IndexOf(' ');
        if (end >= 0) value = value[..end];
        return double.TryParse(value, NumberStyles.Float, CultureInfo.InvariantCulture, out double metric) &&
            double.IsFinite(metric) && metric >= 0 ? metric : null;
    }

    private void UpdatePerformanceStatus()
    {
        bool streaming = connectionState == ConnectionState.Streaming;
        ConnectionSteps.Visibility = streaming ? Visibility.Collapsed : Visibility.Visible;
        LiveMetrics.Visibility = streaming ? Visibility.Visible : Visibility.Collapsed;
        bool live = streaming && (FpsGraph.SampleCount > 0 || LatencyGraph.SampleCount > 0 || BandwidthGraph.SampleCount > 0);
        PerformanceStatus.Text = live ? "Live" : streaming ? "Waiting for data" : "No active stream";
        string brush = live ? "Success" : "Muted";
        PerformanceDot.SetResourceReference(Shape.FillProperty, brush);
        PerformanceStatus.SetResourceReference(TextBlock.ForegroundProperty, brush);
    }

    private void ClearStreamMetrics()
    {
        ActualFps.Text = CapturedFps.Text = "—";
        PipelineStats.ItemsSource = null;
        UpdateRenderedFps(null);
        TargetFps.Text = "Target — FPS";
        VideoMbps.Text = "—";
        if (activeWindows > 0)
        {
            previousSummary = SessionMetrics();
            SessionSummary.Header = "Previous session report";
        }
        activeWindows = 0;
        activeSeconds = renderedFrames = freshFrames = peakGap = longIntervals = totalDrops = 0;
        telemetryStart = Stopwatch.GetTimestamp();
        telemetryClockOffset = null;
        FpsGraph.Clear();
        FpsGraph.Maximum = 144;
        BandwidthGraph.Clear();
        BandwidthGraph.Maximum = 144;
        UpdatePerformanceStatus();
    }

    private void UpdateRenderedFps(double? fps)
    {
        lastRenderRate = fps;
        lastRenderedSample = fps.HasValue ? Environment.TickCount64 : null;
        if (!fps.HasValue)
        {
            RenderLatency.Text = "—";
            LatencyGraph.Clear();
            TimingRows.ItemsSource = FrameRows.ItemsSource = null;
            pipelineAvailable = false;
            PresentationStats.Text = StreamAdvice.Text = "";
        }
        AndroidRenderFps.Text = DisplayMetric(fps, "F0");
        AndroidFpsMetric.Visibility = fps.HasValue ? System.Windows.Visibility.Visible : System.Windows.Visibility.Collapsed;
    }
}
