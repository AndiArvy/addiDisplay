using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace AddiDisplay.Server;

public sealed class Sparkline : FrameworkElement
{
    // Presentation feedback arrives every second, more often than host counters.
    private const int Capacity = 96;
    private const double WindowSeconds = 60;
    private const double Inset = 4;
    private readonly Queue<(double Time, double? Value)> samples = new(Capacity);
    private readonly ToolTip sampleTip = new();
    private double latest;

    public Sparkline()
    {
        ToolTip = sampleTip;
        ToolTipOpening += (_, _) => UpdateSampleTip();
        MouseMove += (_, _) => { if (sampleTip.IsOpen) UpdateSampleTip(); };
    }

    public static readonly DependencyProperty StrokeProperty = DependencyProperty.Register(nameof(Stroke), typeof(Brush),
        typeof(Sparkline), new FrameworkPropertyMetadata(Brushes.Transparent, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty GuideProperty = DependencyProperty.Register(nameof(Guide), typeof(Brush),
        typeof(Sparkline), new FrameworkPropertyMetadata(Brushes.Transparent, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty MaximumProperty = DependencyProperty.Register(nameof(Maximum), typeof(double),
        typeof(Sparkline), new FrameworkPropertyMetadata(120d, FrameworkPropertyMetadataOptions.AffectsRender),
        value => value is double scale && double.IsFinite(scale) && scale > 0);
    public static readonly DependencyProperty TargetProperty = DependencyProperty.Register(nameof(Target), typeof(double),
        typeof(Sparkline), new FrameworkPropertyMetadata(0d, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty TargetStrokeProperty = DependencyProperty.Register(nameof(TargetStroke), typeof(Brush),
        typeof(Sparkline), new FrameworkPropertyMetadata(Brushes.Transparent, FrameworkPropertyMetadataOptions.AffectsRender));

    public Brush Stroke { get => (Brush)GetValue(StrokeProperty); set => SetValue(StrokeProperty, value); }
    public Brush Guide { get => (Brush)GetValue(GuideProperty); set => SetValue(GuideProperty, value); }
    public double Maximum { get => (double)GetValue(MaximumProperty); set => SetValue(MaximumProperty, value); }
    public double Target { get => (double)GetValue(TargetProperty); set => SetValue(TargetProperty, value); }
    public Brush TargetStroke { get => (Brush)GetValue(TargetStrokeProperty); set => SetValue(TargetStrokeProperty, value); }
    public string MetricUnit { get; set; } = "";
    public int SampleCount => samples.Count(sample => sample.Value.HasValue);

    public void Append(double time, double? value)
    {
        latest = Math.Max(latest, time);
        if (samples.Count == Capacity) samples.Dequeue();
        samples.Enqueue((latest, value));
        while (samples.Peek().Time < latest - WindowSeconds) samples.Dequeue();
        if (sampleTip.IsOpen) UpdateSampleTip();
        InvalidateVisual();
    }

    public void Clear()
    {
        samples.Clear();
        latest = 0;
        Target = 0;
        if (sampleTip.IsOpen) UpdateSampleTip();
        InvalidateVisual();
    }

    private void UpdateSampleTip()
    {
        double width = Math.Max(1, ActualWidth - 2 * Inset);
        double position = Math.Clamp((Mouse.GetPosition(this).X - Inset) / width, 0, 1);
        double time = latest - (1 - position) * WindowSeconds;
        (double Time, double? Value) nearest = default;
        double distance = double.PositiveInfinity;
        foreach (var sample in samples)
        {
            double gap = Math.Abs(sample.Time - time);
            if (gap >= distance) continue;
            distance = gap;
            nearest = sample;
        }
        sampleTip.Content = nearest.Value is double value && distance <= 4
            ? $"{value:0.#} {MetricUnit} · {latest - nearest.Time:0} s before latest sample"
            : samples.Count == 0 ? "No samples yet" : "No sample at this time";
    }

    protected override void OnRender(DrawingContext drawing)
    {
        const double inset = Inset;
        double width = ActualWidth - 2 * inset;
        double height = ActualHeight - 2 * inset;
        if (width <= 0 || height <= 0) return;

        drawing.DrawRectangle(Brushes.Transparent, null, new Rect(RenderSize));
        double bottom = inset + height;
        var guide = new Pen(Guide, 1);
        for (int tick = 0; tick <= 2; tick++)
        {
            double y = inset + height * tick / 2;
            drawing.DrawLine(guide, new Point(inset, y), new Point(inset + width, y));
        }
        if (Target > 0 && Target <= Maximum)
        {
            double y = bottom - height * Target / Maximum;
            var targetPen = new Pen(TargetStroke, 1) { DashStyle = DashStyles.Dash };
            drawing.DrawLine(targetPen, new Point(inset, y), new Point(inset + width, y));
        }
        if (samples.Count == 0) return;

        var trace = new StreamGeometry();
        var overflow = new StreamGeometry();
        Point? end = null;
        using (var path = trace.Open())
        using (var markers = overflow.Open())
        {
            foreach (var sample in samples)
            {
                if (sample.Value is not double value)
                {
                    end = null;
                    continue;
                }
                double x = inset + width * (1 - (latest - sample.Time) / WindowSeconds);
                var point = new Point(x, bottom - height * (Math.Min(value, Maximum) / Maximum));
                if (end.HasValue) path.LineTo(point, true, true);
                else path.BeginFigure(point, false, false);
                if (value > Maximum)
                {
                    markers.BeginFigure(new Point(x, inset - 3), true, true);
                    markers.LineTo(new Point(x + 3, inset + 2), true, false);
                    markers.LineTo(new Point(x - 3, inset + 2), true, false);
                }
                end = point;
            }
        }
        trace.Freeze();
        overflow.Freeze();
        drawing.DrawGeometry(null, new Pen(Stroke, 1.5) { LineJoin = PenLineJoin.Round, StartLineCap = PenLineCap.Round, EndLineCap = PenLineCap.Round }, trace);
        if (end is Point last) drawing.DrawEllipse(Stroke, null, last, 2, 2);
        drawing.DrawGeometry(Stroke, null, overflow);
    }
}
