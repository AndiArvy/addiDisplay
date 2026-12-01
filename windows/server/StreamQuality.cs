namespace AddiDisplay.Server;

public record StreamQuality(int Percent = 33, int MaxBandwidth = 120, bool Adaptive = false)
{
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
        Math.Clamp(MaxBandwidth, MinBandwidth, MaxBandwidthLimit), wifi && Adaptive);

    public int TargetMbps(int width)
    {
        // Round up to whole Mbps, keeping the former preset targets at their migrated values.
        int fullQuality = width > WideFrameThreshold ? MaxBandwidthLimit : 72;
        return Math.Clamp((fullQuality * Percent + 99) / 100, MinBandwidth, MaxBandwidth);
    }
}
