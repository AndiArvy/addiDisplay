using System.Windows;
using System.Windows.Media;

namespace AddiDisplay.Server;

public sealed class Sparkline : FrameworkElement
{
    private const int Capacity = 24;
    private readonly double[] samples = new double[Capacity];
    private int next;

    public static readonly DependencyProperty StrokeProperty = DependencyProperty.Register(nameof(Stroke), typeof(Brush),
        typeof(Sparkline), new FrameworkPropertyMetadata(Brushes.Transparent, FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty GuideProperty = DependencyProperty.Register(nameof(Guide), typeof(Brush),
        typeof(Sparkline), new FrameworkPropertyMetadata(Brushes.Transparent, FrameworkPropertyMetadataOptions.AffectsRender));

    public Brush Stroke { get => (Brush)GetValue(StrokeProperty); set => SetValue(StrokeProperty, value); }
    public Brush Guide { get => (Brush)GetValue(GuideProperty); set => SetValue(GuideProperty, value); }
    public double MinimumScale { get; set; } = 1;
    public int SampleCount { get; private set; }

    public void Append(double value)
    {
        samples[next] = value;
        next = (next + 1) % Capacity;
        SampleCount = Math.Min(SampleCount + 1, Capacity);
        InvalidateVisual();
    }

    public void Clear()
    {
        if (SampleCount == 0) return;
        next = SampleCount = 0;
        InvalidateVisual();
    }

    protected override void OnRender(DrawingContext drawing)
    {
        const double inset = 3;
        double width = ActualWidth - 2 * inset;
        double height = ActualHeight - 2 * inset;
        if (width <= 0 || height <= 0) return;

        double bottom = inset + height;
        var guide = new Pen(Guide, 1);
        drawing.DrawLine(guide, new Point(inset, bottom), new Point(inset + width, bottom));
        double middle = inset + height / 2;
        drawing.DrawLine(guide, new Point(inset, middle), new Point(inset + width, middle));
        if (SampleCount == 0) return;

        int first = (next - SampleCount + Capacity) % Capacity;
        double maximum = MinimumScale;
        for (int i = 0; i < SampleCount; i++) maximum = Math.Max(maximum, samples[(first + i) % Capacity] * 1.15);
        Point Position(int i) => new(inset + width * (Capacity - SampleCount + i) / (Capacity - 1),
            bottom - height * (samples[(first + i) % Capacity] / maximum));

        var trace = new StreamGeometry();
        using (var path = trace.Open())
        {
            path.BeginFigure(Position(0), false, false);
            for (int i = 1; i < SampleCount; i++) path.LineTo(Position(i), true, true);
        }
        trace.Freeze();
        drawing.DrawGeometry(null, new Pen(Stroke, 1.6) { LineJoin = PenLineJoin.Round }, trace);
        drawing.DrawEllipse(Stroke, null, Position(SampleCount - 1), 2.4, 2.4);
    }
}
