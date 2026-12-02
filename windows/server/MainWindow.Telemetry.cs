using System.Diagnostics;
using System.Globalization;
using System.Windows.Controls;
using Shape = System.Windows.Shapes.Shape;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private long telemetryStart = Stopwatch.GetTimestamp();
    private double? telemetryClockOffset;
    private long? lastRenderedSample;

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
        FpsGraph.Append(time, sent);
        LatencyGraph.Append(time, encode);
        BandwidthGraph.Append(time, bandwidth);
        UpdatePerformanceStatus();
    }

    private static string DisplayMetric(double? value, string format) => value?.ToString(format, CultureInfo.CurrentCulture) ?? "—";

    private static double? ReadMetric(string line, string key)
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
        bool live = streaming && (FpsGraph.SampleCount > 0 || LatencyGraph.SampleCount > 0 || BandwidthGraph.SampleCount > 0);
        PerformanceStatus.Text = live ? "Live" : streaming ? "Waiting for data" : "No active stream";
        string brush = live ? "Success" : "Muted";
        PerformanceDot.SetResourceReference(Shape.FillProperty, brush);
        PerformanceStatus.SetResourceReference(TextBlock.ForegroundProperty, brush);
    }

    private void ClearStreamMetrics()
    {
        ActualFps.Text = CapturedFps.Text = "—";
        UpdateRenderedFps(null);
        TargetFps.Text = "Target — FPS";
        EncodeLatency.Text = VideoMbps.Text = "—";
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
        lastRenderedSample = fps.HasValue ? Environment.TickCount64 : null;
        AndroidRenderFps.Text = DisplayMetric(fps, "F0");
        AndroidFpsMetric.Visibility = fps.HasValue ? System.Windows.Visibility.Visible : System.Windows.Visibility.Collapsed;
        ActualFps.FontSize = fps.HasValue ? 26 : 36;
    }
}
