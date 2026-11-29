# Desktop UI refresh

The Windows WPF app now uses the requested navy, mint, and text palette through application resources. The dashboard has compact branding, a device card, proportional display controls, and three separate FPS measurements. Settings contains connection selection, USB accessory driver management, and display driver repair. Diagnostics contains recovery instructions, detailed errors, and session logs. About explains preview limitations and window-close behavior.

The connection badge distinguishes disconnected, detected, ready, connecting, streaming, reconnecting, and error states. A running host alone does not set Streaming: the host must confirm the display session. Apply changes appears only when the selected mode or FPS differs from the active session; reverting a selection hides it again. Stop remains available while waiting for device permission. Errors clear stale metrics and expose Diagnostics. Discovery failures do not retain an actionable stale device list.

The navigation rail collapses below 900 logical pixels; the minimum window is 640 by 520. Content is capped at 1240 logical pixels and scrolls when necessary. The initial window is limited to the Windows work area. Controls have keyboard focus indicators, associated input labels, and text alongside state colors. Windows keeps its native caption buttons with a dark title bar where supported. Window bounds and maximized state are saved separately from streaming preferences. Arrange displays opens Windows Display Settings. Minimize keeps streaming; closing stops the session.

Android follows the palette and compact header, groups secondary preferences under More settings, labels FPS as a target, and shows Apply changes only after a selection changes. USB negotiation, profile selection, and stream transport remain intact.

## Verification

Run the hardware-independent WPF checks and generate review images:

```powershell
dotnet run --project tests/windows-ui-smoke/UiSmoke.csproj -c Release -- out/ui-review
```

The harness renders the real XAML without showing a window or starting device discovery. It checks empty/ready/unauthorized states, multiple devices, USB service gating, connecting, confirmed streaming, pending and reverted settings, independent FPS parsing, error recovery, and page navigation. Review images cover compact and wide layouts, and rendering at 100%, 125%, 150%, and 200%. This is offscreen layout/render verification; real monitor DPI changes and a physical streaming session still require manual validation.

Build Android, including the existing profile-change instrumentation APK:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build-android.ps1 -BuildTests
```

No latency, decoder timing, or other unmeasured values are invented. Automatic quality selection, tray support, an update service, and new driver/transport capabilities are outside this UI change. Existing hardware-dependent limitations and unlocked FPS targets still apply.
