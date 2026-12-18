using System.Diagnostics;
using System.Globalization;
using System.Windows;
using System.Windows.Controls;
using Shape = System.Windows.Shapes.Shape;

namespace AddiDisplay.Server;

public partial class MainWindow
{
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
        EncodeLatency.Text = DisplayMetric(encode, "F1");
        VideoMbps.Text = DisplayMetric(bandwidth, "F1");
        string Metric(string key, string format = "F1") => DisplayMetric(ReadMetric(line, key), format);
        PipelineStats.Text = $"Send {Metric("send_ms=")} ms   ·   Copy {Metric("copy_ms=")} ms\n" +
            $"Repeated {Metric("repeated_fps=")} FPS   ·   Host drops {Metric("dropped_raw=", "F0")}";
        FpsGraph.Append(time, sent);
        LatencyGraph.Append(time, encode);
        BandwidthGraph.Append(time, bandwidth);
        UpdatePerformanceStatus();
    }

    private static string DisplayMetric(double? value, string format) => value?.ToString(format, CultureInfo.CurrentCulture) ?? "—";

    private void UpdatePresentationMetrics(string line)
    {
        int preset = (int)(ReadMetric(line, "latency=") ?? -1);
        if (preset < 0 || preset >= LatencyOptions.Length) return;
        string Milliseconds(string key) => ReadMetric(line, key) is double us && us > 0 ? (us / 1000).ToString("F1") : "—";
        PresentationStats.Text = $"{LatencyOptions[preset].Label}   ·   Lead {Milliseconds("lead_us=")} ms\n" +
            $"Frame p95 / p99   {Milliseconds("p95_us=")} / {Milliseconds("p99_us=")} ms\n" +
            $"Android drops {DisplayMetric(ReadMetric(line, "drops="), "F0")}\n" +
            $"Render round trip {Milliseconds("render_roundtrip_us=")} ms";
        if (ReadMetric(line, "window_us=") is not > 0)
        {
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
        PresentationStats.Text +=
            $"\nFirst render {Milliseconds("first_render_us=")} ms   ·   Decoder setup {Milliseconds("decoder_start_us=")} ms\n" +
            $"\n{ConnectionMethodLabel}   ·   {finding}\n" +
            $"Fresh / sent {Scaled("fresh_millifps=")} / {Scaled("sent_millifps=")} FPS\n" +
            $"GPU copy mean / peak {Scaled("copy_us=")} / {Scaled("peak_copy_us=")} ms\n" +
            $"Peak encode / send {Scaled("peak_encode_us=")} / {Scaled("peak_send_us=")} ms\n" +
            $"Arrival lag {Number("arrival_ms=")} ms   ·   Peak gap {Scaled("max_gap_us=")} ms\n" +
            $"Decoder queue {Number("queue_frames=")} frames   ·   Age {Scaled("queue_age_us=")} ms\n" +
            $"Decode to render {Milliseconds("decode_to_render_us=")} ms   ·   Long intervals {Number("new_missed=")}\n" +
            $"New drops   PC {Number("host_drops=")}   ·   Android {Number("android_drops=")}";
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
        SessionSummaryText.Text = $"{ConnectionMethodLabel} · {streamingSize} · target {activeFps} FPS\n" +
            $"{++activeWindows} active reports · {activeSeconds:F1} s sampled\n" +
            $"Average fresh / rendered · {freshFrames / activeSeconds:F1} / {renderedFrames / activeSeconds:F1} FPS\n" +
            $"Longest gap {peakGap:F1} ms · {longIntervals:F0} long intervals · {totalDrops:F0} drops";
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
        PipelineStats.Text = "";
        UpdateRenderedFps(null);
        TargetFps.Text = "Target — FPS";
        EncodeLatency.Text = VideoMbps.Text = "—";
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
        LatencyGraph.Clear();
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
            pipelineAvailable = false;
            PresentationStats.Text = StreamAdvice.Text = "";
        }
        AndroidRenderFps.Text = DisplayMetric(fps, "F0");
        AndroidFpsMetric.Visibility = fps.HasValue ? System.Windows.Visibility.Visible : System.Windows.Visibility.Collapsed;
    }
}
