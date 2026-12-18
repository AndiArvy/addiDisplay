using System.IO;
using System.Runtime.InteropServices;
using System.Security;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Win32;

namespace AddiDisplay.Server;

public partial class MainWindow
{
    private const int WmSettingChange = 0x001A;
    private const int WmThemeChanged = 0x031A;
    private const int DwmUseDarkMode = 20;
    private const int DwmBorderColor = 34;
    private const int DwmCaptionColor = 35;
    private const int DwmTextColor = 36;
    private const int DwmDefaultColor = -1;
    private string themePreference = "dark";
    private bool lightTheme;

    private void ThemeButton_Click(object sender, RoutedEventArgs e)
    {
        var menu = ThemeButton.ContextMenu;
        menu.PlacementTarget = ThemeButton;
        menu.IsOpen = true;
    }

    private void ThemeChoice_Click(object sender, RoutedEventArgs e) => SetTheme((string)((MenuItem)sender).Tag, persist: true);

    private void ThemeOptions_Changed(object sender, SelectionChangedEventArgs e)
    {
        if (ThemeOptions.SelectedValue is string value && value != themePreference)
            SetTheme(value, persist: true);
    }

    private void SetTheme(string? preference, bool persist = false)
    {
        themePreference = preference is "light" or "system" ? preference : "dark";
        RefreshAppearance();
        if (persist && settings.Theme != themePreference)
        {
            settings = settings with { Theme = themePreference };
            if (!SaveSettings()) ShowToast("Could not save the theme for next time.", error: true);
        }
    }

    private static bool SystemPrefersLight()
    {
        const string personalize = @"HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Themes\Personalize";
        try { return Registry.GetValue(personalize, "AppsUseLightTheme", 1) is not 0; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or SecurityException) { return true; }
    }

    private void RefreshAppearance()
    {
        lightTheme = themePreference == "light" || (themePreference == "system" && SystemPrefersLight());
        string resource = $"/addiDisplay;component/Themes/{(lightTheme ? "Light" : "Dark")}.xaml";
        var dictionaries = Resources.MergedDictionaries;
        if (dictionaries[0].Source.OriginalString != resource)
            dictionaries[0] = new ResourceDictionary { Source = new Uri(resource, UriKind.Relative) };
        var menuResources = ThemeButton.ContextMenu.Resources.MergedDictionaries;
        if (menuResources.Count == 0) menuResources.Add(dictionaries[0]);
        else if (menuResources[0] != dictionaries[0]) menuResources[0] = dictionaries[0];
        foreach (Window dialog in OwnedWindows)
        {
            if (dialog.Resources.MergedDictionaries.Count == 0) continue;
            dialog.Resources.MergedDictionaries[0] = dictionaries[0];
            ApplyCaption(dialog);
        }

        ThemeOptions.SelectedValue = themePreference;
        ThemeLabel.Text = themePreference switch { "light" => "Light", "system" => "System", _ => "Dark" };
        string icon = themePreference switch { "light" => "SunIcon", "system" => "SystemThemeIcon", _ => "MoonIcon" };
        ThemeIcon.Data = (Geometry)FindResource(icon);
        foreach (MenuItem choice in ThemeButton.ContextMenu.Items)
            choice.IsChecked = Equals(choice.Tag, themePreference);
        string label = $"Choose theme ({ThemeLabel.Text})";
        ThemeButton.ToolTip = label;
        AutomationProperties.SetName(ThemeButton, label);
        TryUpdateTitleBar();
    }

    private void InitializeTitleBar()
    {
        HwndSource.FromHwnd(new WindowInteropHelper(this).Handle)?.AddHook(OnAppearanceMessage);
        TryUpdateTitleBar();
    }

    private IntPtr OnAppearanceMessage(IntPtr window, int message, IntPtr wParam, IntPtr lParam, ref bool handled)
    {
        if (themePreference == "system" && message is WmSettingChange or WmThemeChanged)
            Dispatcher.BeginInvoke(DispatcherPriority.Background, (Action)(() =>
            {
                if (themePreference == "system" && SystemPrefersLight() != lightTheme) RefreshAppearance();
            }));
        return IntPtr.Zero;
    }

    private static int ColorRef(Color color) => color.R | (color.G << 8) | (color.B << 16);

    [DllImport("dwmapi.dll")]
    private static extern int DwmSetWindowAttribute(IntPtr handle, int attribute, ref int value, int size);

    private bool TryUpdateTitleBar() => ApplyCaption(this);

    private bool ApplyCaption(Window window)
    {
        IntPtr handle = new WindowInteropHelper(window).Handle;
        if (handle == IntPtr.Zero) return false;

        bool SetAttribute(int attribute, int value) => DwmSetWindowAttribute(handle, attribute, ref value, sizeof(int)) == 0;
        int PaletteColor(string resource) => SystemParameters.HighContrast ? DwmDefaultColor : ColorRef(((SolidColorBrush)FindResource(resource)).Color);

        SetAttribute(DwmUseDarkMode, !lightTheme && !SystemParameters.HighContrast ? 1 : 0);
        if (!OperatingSystem.IsWindowsVersionAtLeast(10, 0, 22000)) return false;
        bool caption = SetAttribute(DwmCaptionColor, PaletteColor("Background"));
        bool text = SetAttribute(DwmTextColor, PaletteColor("Ink"));
        bool border = SetAttribute(DwmBorderColor, PaletteColor("Line"));
        return caption && text && border;
    }
}
