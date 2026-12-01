using System.Globalization;
using System.Windows.Controls;
using Shape = System.Windows.Shapes.Shape;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private void UpdateStreamMetrics(string line)
    {
        var sent = ReadMetric(line, "recent_fps=") ?? ReadMetric(line, "avg_fps=");
        var captured = ReadMetric(line, "recent_capture_fps=") ?? ReadMetric(line, "captured_fps=");
        var encode = ReadMetric(line, "encode_ms=");
        var bandwidth = ReadMetric(line, "recent_mbps=") ?? ReadMetric(line, "Mbps=");

        if (sent is double fps)
        {
            ActualFps.Text = $"{fps:F1}";
            FpsGraph.Append(fps);
        }
        if (captured is double captureFps) CapturedFps.Text = $"{captureFps:F1}";
        if (encode is double latency)
        {
            EncodeLatency.Text = $"{latency:F1}";
            LatencyGraph.Append(latency);
        }
        if (bandwidth is double mbps)
        {
            VideoMbps.Text = $"{mbps:F2}";
            BandwidthGraph.Append(mbps);
        }
        UpdatePerformanceStatus();
    }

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
        PerformanceStatus.Text = live ? "Live" : streaming ? "Waiting for data" : "Idle";
        string brush = live ? "Accent" : "Muted";
        PerformanceDot.SetResourceReference(Shape.FillProperty, brush);
        PerformanceStatus.SetResourceReference(TextBlock.ForegroundProperty, brush);
    }

    private void ClearStreamMetrics()
    {
        ActualFps.Text = CapturedFps.Text = AndroidRenderFps.Text = TargetFps.Text = "—";
        EncodeLatency.Text = VideoMbps.Text = "—";
        FpsGraph.Clear();
        LatencyGraph.Clear();
        BandwidthGraph.Clear();
        UpdatePerformanceStatus();
    }
}
