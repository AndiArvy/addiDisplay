using System.Windows;
using System.Windows.Controls;
using System.Windows.Threading;
using Tray = System.Windows.Forms;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private Tray.NotifyIcon? trayIcon;
    private WindowState trayWindowState;
    private bool closePromptOpen;

    private void InitializeTray()
    {
        trayWindowState = WindowState;
        StateChanged += (_, _) =>
        {
            if (WindowState != WindowState.Minimized)
            {
                trayWindowState = WindowState;
                return;
            }
            _ = Dispatcher.BeginInvoke(DispatcherPriority.Background, () =>
            {
                if (WindowState == WindowState.Minimized) MoveToTray();
            });
        };
        Closed += (_, _) =>
        {
            if (trayIcon == null) return;
            var menu = trayIcon.ContextMenuStrip;
            var icon = trayIcon.Icon;
            trayIcon.Dispose();
            menu?.Dispose();
            icon?.Dispose();
        };
    }

    private Tray.NotifyIcon CreateTrayIcon()
    {
        using var stream = Application.GetResourceStream(new Uri("/addiDisplay;component/Assets/addiDisplay.ico", UriKind.Relative)).Stream;
        var tray = new Tray.NotifyIcon { Icon = new System.Drawing.Icon(stream), Text = "addiDisplay" };
        var menu = new Tray.ContextMenuStrip();
        menu.Items.Add("Open addiDisplay", null, (_, _) => RestoreFromTray());
        menu.Items.Add(new Tray.ToolStripSeparator());
        menu.Items.Add("Quit addiDisplay", null, (_, _) =>
        {
            closeRequested = true;
            Close();
        });
        tray.ContextMenuStrip = menu;
        tray.MouseClick += (_, e) =>
        {
            if (e.Button == Tray.MouseButtons.Left) RestoreFromTray();
        };
        return tray;
    }

    private void MoveToTray()
    {
        if (!IsVisible || closeRequested) return;
        trayIcon ??= CreateTrayIcon();
        trayIcon.Visible = true;
        Hide();
    }

    private void RestoreFromTray()
    {
        if (trayIcon?.Visible != true || closeRequested) return;
        WindowState = trayWindowState;
        Show();
        Activate();
        trayIcon.Visible = false;
    }

    private bool ConfirmStreamingClose()
    {
        if (closePromptOpen) return false;
        var dialog = CreateConfirmationWindow("Close addiDisplay?", 520);
        var body = new StackPanel { Margin = new Thickness(24) };
        body.Children.Add(new TextBlock { Text = "Streaming is active.", FontWeight = FontWeights.SemiBold });
        body.Children.Add(new TextBlock
        {
            Text = "Minimize to the system tray to keep streaming.",
            Style = (Style)FindResource("Description")
        });
        var actions = new WrapPanel { HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 20, 0, 0) };
        var cancel = new Button { Content = "Cancel", IsCancel = true, Margin = new Thickness(0, 0, 8, 0) };
        var close = new Button
        {
            Content = "Close and stop streaming", Tag = "Disconnect",
            Style = (Style)FindResource("ConnectionStopButton"), Margin = new Thickness(0, 0, 8, 0)
        };
        var minimize = new Button
        {
            Content = "Minimize to tray", IsDefault = true, Style = (Style)FindResource("PrimaryButton")
        };
        close.Click += (_, _) => dialog.DialogResult = true;
        minimize.Click += (_, _) =>
        {
            dialog.DialogResult = false;
            _ = Dispatcher.BeginInvoke(DispatcherPriority.Background, MoveToTray);
        };
        actions.Children.Add(cancel);
        actions.Children.Add(close);
        actions.Children.Add(minimize);
        body.Children.Add(actions);
        dialog.Content = body;
        dialog.Loaded += (_, _) => minimize.Focus();

        closePromptOpen = true;
        try { return dialog.ShowDialog() == true; }
        finally { closePromptOpen = false; }
    }
}
