# Native touch test guide

addiDisplay accepts up to ten fingers over USB accessory, ADB, or paired Wi-Fi. In Windows Settings, choose **Windows Touch (driver-free)** for `PT_TOUCH` on the interactive desktop or **HID Touchscreen** to test the Windows device and monitor association with the development driver. Android forwards touch from the video surface. Opening its display controls or Settings cancels active contacts.

## Setup

1. Extract the full [Windows bundle](../README.md#download-and-install) and install its APK. ADB can upgrade the app on an authorized device.
2. Start `addiDisplay.exe`. Turn on **Settings > Touch input > Enable touch input** and select **Windows Touch (driver-free)**. This uses the Windows synthetic pointer API in a standard Windows session. Input targets the addiDisplay monitor on the interactive desktop. [Microsoft synthetic pointer API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-injectsyntheticpointerinput)
3. To test the enumerated HID device, select **HID Touchscreen**. Use the install or repair action next to **HID touchscreen driver** on a Windows 11 x64 test system that can load its development signature. Start addiDisplay as administrator for this mode. **Diagnostics > Troubleshooting data > Open session logs** opens the folder containing the setup receipt `touch-install.json` and `touch-install.log`. [Microsoft kernel signing policy](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-)
4. While the stream is running, open `tools\addi-touch-check.exe`. It places a grid on the addiDisplay monitor. Its window counts `PT_TOUCH` contacts and shows each active pointer ID and position. Press Esc on the PC to close it.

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

With Secure Boot enabled, the live Vivo V2151 USB accessory test at 2404 × 1080 and 90 FPS produced three Windows `PT_TOUCH` downs and three ups from a synthetic Android tap and two-finger hold. The two held contacts retained their IDs through an 800 ms pause and a move. Five- and ten-contact physical tests and live touch over ADB and Wi-Fi remain open.

If Settings reports **Code 52**, Windows found the driver package and blocked its signature under kernel signing policy. Check the current status with `addi-host.exe --touch-status`. A Microsoft-signed package is required for normal deployment under that policy. [Microsoft Code 52 documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/cm-prob-unsigned-driver).

If the Settings status reports an association error, run `tools\addi-touch-check.exe --list` while the stream is active. It prints Windows pointer devices, their mapped monitors, contact capacity, and physical range. The addiDisplay preview reports ten contacts and approximately 25,730 × 15,672 HIMETRIC. Windows **Tablet PC Settings > Setup** provides a manual way to verify or repair association. Reconnect after a mapping change. [Microsoft digitizer display mapping](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/digitizer-display-mapping).

To remove the preview HID driver, pause the stream and run `tools\uninstall-touch.ps1` in an administrator PowerShell session. It uses the touch installation receipt to check the device and driver package. Turn off **Enable touch input** in Settings to return to video-only sessions.
