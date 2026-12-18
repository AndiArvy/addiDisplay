using System.Text.RegularExpressions;
using System.Text.Json.Serialization;

namespace AddiDisplay.Server;

public record BenchmarkResult(DisplayPreferences Mode, string Encoder, double Rendered, double P99Ms,
    double RoundTripMs, double Drops, double Missed)
{
    internal double Delivery => Math.Min(1, Rendered / Mode.Fps);
    internal double TailPeriods => P99Ms * Mode.Fps / 1000;
    internal string? Rejection => Delivery < .95 ? "below 95% of target"
        : TailPeriods > 2.001 ? "p99 over two frames"
        : Drops + Missed > Mode.Fps * .05 * StreamBenchmark.Samples ? "too many drops or gaps" : null;
    internal bool Stable => Rejection == null;
    // Prefer native detail when delivery is comparable. Penalize gaps and delay
    // even when the average frame rate looks good.
    internal double Score => Rendered + (Mode.Resolution == "native" ? 32 : 0)
        - 100 * (1 - Delivery) - 10 * Math.Max(0, TailPeriods - 1) - RoundTripMs / 5
        - (Drops + Missed) * 100 / (Mode.Fps * StreamBenchmark.Samples);

    private static string Title(string key) => key switch
    {
        "fast" => "Ultra Low Latency",
        { Length: > 0 } => char.ToUpperInvariant(key[0]) + key[1..],
        _ => "Unknown"
    };
    internal string Label => $"{Title(Mode.Resolution)} {Mode.Fps} FPS · {Encoder} · {Title(Mode.Latency)} · {(Mode.ImageSettings?.Mode == "custom" ? $"{Mode.ImageSettings.Manual} Mbps" : Mode.ImageSettings?.Mode)} quality";
    internal string Description => $"{Label} · {Rejection ?? "stable"}\n" +
        $"{Rendered:F1} FPS · worst p99 {P99Ms:F1} ms · round trip {RoundTripMs:F1} ms · {Drops:F0} drops · {Missed:F0} long intervals";
}

public record BenchmarkReport(DateTimeOffset Time, BenchmarkResult[] Results)
{
    [JsonIgnore]
    public BenchmarkResult? Best => Results.Where(r => r.Stable).MaxBy(r => r.Score);
}

internal sealed class StreamBenchmark(DisplayPreferences mode)
{
    internal const int Samples = 6;
    private readonly List<(double Fps, double Tail, double Trip, double Drops, double Missed)> rows = [];
    public int Windows { get; private set; }
    private bool connected;
    private string? expectedSize;
    private string? encoder;
    private double? rendered;
    public DisplayPreferences Mode => mode;
    public TaskCompletionSource<BenchmarkResult> Completion { get; } = new(TaskCreationOptions.RunContinuationsAsynchronously);

    public static DisplayPreferences[] Candidates(DisplayPreferences current, bool nvidia)
    {
        var image = current.ImageSettings!;
        var lighter = image.Mode == "custom" ? image with { Manual = Math.Max(3, image.Manual * 3 / 4) }
            : image with { Mode = "low" };
        var edited = current with { Preset = "Custom" };
        var fast = nvidia ? "nvenc-p1" : current.Encoder;
        return [
            current,
            edited with { Resolution = "native", Fps = 90, Latency = "adaptive", Encoder = nvidia ? "nvenc-p3" : current.Encoder },
            edited with { Resolution = "half", Fps = 120, Latency = "adaptive", Encoder = fast, ImageSettings = lighter },
            edited with { Resolution = "half", Fps = 60, Latency = "balanced", ImageSettings = lighter }
        ];
    }

    public void Read(string line)
    {
        if (Completion.Task.IsCompleted) return;
        if (line.StartsWith("Device: ") && Metric("native_width") is double width && Metric("native_height") is double height)
        {
            if (Metric("temporary_modes") != 1)
            {
                Completion.TrySetException(new System.IO.IOException("Use a compatible receiver for temporary modes."));
                return;
            }
            var target = ModeChoice.ForSize((int)width, (int)height).First(m => m.Key == mode.Resolution);
            expectedSize = $"Connected: {target.Width}x{target.Height} @ {mode.Fps} HEVC";
        }
        if (line.StartsWith("Connected: "))
        {
            if (connected || line != expectedSize) Fail("Stream restarted or requested mode was overridden.");
            connected = true;
        }
        if (line.StartsWith("Encoder: "))
        {
            var match = Regex.Match(line, @"backend=(NVENC|Intel|AMD)\b");
            if (match.Success) encoder = match.Groups[1].Value + (line.Contains("preset=P1") ? " P1" : line.Contains("preset=P3") ? " P3" : "");
        }
        if (line.StartsWith("Encoder fallback: ")) Fail("Encoder fell back to a different setting.");
        if (!connected) return;
        double? Metric(string name) => MainWindow.ReadMetric(line, name + "=");
        if (line.StartsWith("Display metrics: ") || line.StartsWith("Wi-Fi metrics: "))
            rendered = Metric("rendered_millifps") / 1000;
        if (!line.StartsWith("Presentation: ")) return;
        double? fps = rendered;
        rendered = null;
        if (++Windows <= 2) return;
        string[] presets = ["balanced", "fast", "smooth", "adaptive"];
        if (Metric("latency") != Array.IndexOf(presets, mode.Latency))
        {
            Completion.TrySetException(new System.IO.IOException("Select Follow PC on Android before testing."));
            return;
        }
        if (Metric("thermal") >= 3)
        {
            Completion.TrySetException(new System.IO.IOException("Android is too warm for a reliable comparison. Pause streaming before retesting."));
            return;
        }
        if (encoder == null || fps is not > 0 || fps > mode.Fps * 1.25 ||
            Metric("window_us") is not (>= 750000 and <= 1500000) ||
            Metric("p99_us") is not double tail || tail <= 0 ||
            Metric("render_roundtrip_us") is not double trip || trip <= 0 ||
            Metric("host_drops") is not double pc || Metric("android_drops") is not double android ||
            Metric("new_missed") is not double missed)
        {
            Fail("Incomplete feedback. Check the connection and receiver version.");
            return;
        }
        rows.Add((fps.Value, tail / 1000, trip / 1000, pc + android, missed));
        if (rows.Count == Samples)
            Completion.TrySetResult(new(mode, encoder, rows.Average(r => r.Fps), rows.Max(r => r.Tail),
                rows.Average(r => r.Trip), rows.Sum(r => r.Drops), rows.Sum(r => r.Missed)));
    }

    public void Fail(string reason) => Completion.TrySetException(new InvalidOperationException(reason));
}
