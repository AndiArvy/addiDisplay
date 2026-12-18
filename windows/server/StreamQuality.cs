namespace AddiDisplay.Server;

public record StreamQuality(int Percent = 33, int MaxBandwidth = 120, bool Adaptive = false,
    string Mode = "legacy", int Manual = 40)
{
    public static readonly string[] Modes = ["auto", "low", "balanced", "high", "maximum", "custom"];
    public static StreamQuality Automatic => new(Mode: "auto");
    public const int MinPercent = 1;
    public const int MaxPercent = 100;
    public const int MinBandwidth = 3;
    public const int MaxBandwidthLimit = 120;
    public const int WideFrameThreshold = 2000;

    public static StreamQuality FromPreset(string? preset, bool wifi) => preset switch
    {
        "high" => new(66),
        "maximum" => new(100),
        "wireless" => new(10, 12),
        "auto" when wifi => new(10, 12, true),
        _ => new()
    };

    public StreamQuality Normalize(bool wifi) => new(Math.Clamp(Percent, MinPercent, MaxPercent),
        Math.Clamp(MaxBandwidth, MinBandwidth, MaxBandwidthLimit), wifi && Adaptive,
        Modes.Contains(Mode) ? Mode : "legacy", Math.Clamp(Manual, 3, 120));

    public StreamQuality Resolve(int width) => Mode != "legacy" || width <= 0 ? this
        : this with { Mode = "custom", Manual = TargetMbps(width) };

    public int TargetMbps(int width, int height, int fps, bool capped = true)
    {
        if (Mode == "legacy") return TargetMbps(width);
        if (Mode == "custom") return Manual;
        // Must match StreamQuality::streamingTarget in the native host.
        int weight = Mode switch { "low" => 50, "balanced" => 85, "high" => 150, "maximum" => 250, _ => 100 };
        const long unit = 213600, divisor = unit * 90 * 100;
        long scaled = (8 * unit + (long)width * height) * (fps + 30) * weight;
        return Math.Clamp((int)((scaled + divisor - 1) / divisor), 3, capped ? MaxBandwidth : 120);
    }

    public IEnumerable<string> Arguments()
    {
        yield return "--streaming-quality";
        yield return Mode;
        if (Mode == "legacy") { yield return "--image-quality"; yield return Percent.ToString(); }
        yield return Mode == "custom" ? "--target-mbps" : "--max-bandwidth";
        yield return (Mode == "custom" ? Manual : MaxBandwidth).ToString();
        if (Adaptive) { yield return "--quality"; yield return "auto"; }
    }

    public int TargetMbps(int width)
    {
        // Round up to whole Mbps, keeping the former preset targets at their migrated values.
        int fullQuality = width > WideFrameThreshold ? MaxBandwidthLimit : 72;
        return Math.Clamp((fullQuality * Percent + 99) / 100, MinBandwidth, MaxBandwidth);
    }
}
