using System.Windows.Controls.Primitives;

namespace AddiDisplay.Server;

public sealed class ConfirmedSwitch : ToggleButton
{
    public event EventHandler? ToggleRequested;

    // User and automation input both request the change. Windows reports the final state.
    protected override void OnToggle() => ToggleRequested?.Invoke(this, EventArgs.Empty);
}
