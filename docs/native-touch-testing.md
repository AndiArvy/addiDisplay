# Windows touch and pointer test guide

addiDisplay accepts Android input over USB accessory, ADB, or paired Wi-Fi. **Windows Touch** sends up to ten simultaneous contacts. **Pointer** uses one finger to click and drag on the interactive desktop. Android forwards touches from the streamed image. Opening its display controls or Settings cancels the gesture.

## Setup

1. Extract the full [Windows bundle](../README.md#download-and-install) and install its APK. ADB can upgrade the app on an authorized device.
2. Start `addiDisplay.exe`. Turn on **Settings > Touch input > Enable touch input** and select **Windows Touch** or **Pointer**. Changing the method restarts the stream.
3. For **Windows Touch**, open `tools\addi-touch-check.exe` while streaming. It places a grid on the addiDisplay monitor and shows each active `PT_TOUCH` contact. Press Esc on the PC to close it. For **Pointer**, open an ordinary Windows app on the addiDisplay monitor and test clicking and dragging there. [Microsoft synthetic pointer API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-injectsyntheticpointerinput) · [Microsoft mouse input API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-sendinput)

## Checks on a connected device

| Action | Expected result |
| --- | --- |
| Tap near each corner, then drag across the grid | The marker follows the finger on the addiDisplay monitor. The active count goes back to zero after release. |
| Hold one finger still and move a second finger | Two distinct IDs remain active. Only the moving marker changes position. |
| Try 5 and then 10 simultaneous fingers where the Android device supports them | Peak matches the number of distinct fingers reported by Android, up to ten. |
| Open Android settings, press Home, or disconnect while touching | Contacts clear. A new gesture works after the session or video surface comes back. |
| Change resolution or FPS, then repeat the corner test | The new session starts fresh and normalized coordinates cover the video surface. |
| In the same session, reposition the virtual monitor left of or above the primary display | Input still lands on the virtual monitor. Reopen the grid after the Windows display change. |
| Repeat over USB accessory, ADB, and Wi-Fi | Each transport supports independent touch input while displaying video. |

In **Pointer**, tap near each corner and drag an item across the virtual monitor. Hold a second finger down during the drag. The mouse follows the first finger until it lifts. Disconnect or open Android display controls during a drag and check that the mouse button releases.

With Secure Boot enabled, the live Vivo V2151 USB accessory test at 2404 × 1080 and 90 FPS produced three Windows `PT_TOUCH` downs and three ups from a synthetic Android tap and two-finger hold. The two held contacts retained their IDs through an 800 ms pause and a move. Five- and ten-contact physical tests and live touch over ADB and Wi-Fi remain open.

If input stops after switching away from the interactive desktop, return to it and reconnect. To remove a driver from an earlier HID preview, pause the stream and run `tools\uninstall-touch.ps1` in an administrator PowerShell session. Turn off **Enable touch input** in Settings for video-only sessions.
