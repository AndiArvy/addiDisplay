# Native touch test guide

addiDisplay 0.7.2 adds a development preview of the Windows HID touchscreen. It accepts up to ten Android fingers over USB accessory, ADB, or paired Wi-Fi. The display and touchscreen use the same Container ID. Windows must report the touchscreen mapped to the addiDisplay monitor for the host to enable input. The preview uses the landscape display stream and the full Android video surface.

## Setup

1. Extract the full 0.7.2 bundle. Install or update `addiDisplay.apk` on Android. ADB can install it when it finds an authorized device.
2. Use Windows 11 x64 on a test system that can load development-signed kernel drivers. This bundle carries the project's development signature. Stock Windows kernel signing policy requires a Microsoft-signed package for normal deployment. [Microsoft kernel signing policy](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/kernel-mode-code-signing-policy--windows-vista-and-later-) · [Microsoft test signing documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/the-testsigning-boot-configuration-option).
3. In Windows addiDisplay Settings, select **Install touch driver**. The installer records the PnP instance and problem code in `touch-install.json` and writes `touch-install.log` in the Diagnostics log directory. The setup is scoped to `Root\ADDI_TOUCH`. Video can run when the touch driver is unavailable.
4. Start `addiDisplay.exe` as administrator, select **Enable native touch**, then connect Android by the method you want to test. Touch status appears in Settings after the video session starts.
5. While the stream is running, open `tools\addi-touch-check.exe`. It places a grid on the addiDisplay monitor. Its window counts `PT_TOUCH` contacts and shows each active pointer ID and position. Press Esc on the PC to close it.

## Checks on a connected device

| Action | Expected result |
| --- | --- |
| Tap near each corner, then drag across the grid | The marker follows the finger on the addiDisplay monitor. The active count goes back to zero after release. |
| Hold one finger still and move a second finger | Two distinct IDs remain active. Only the moving marker changes position. |
| Try 5 and then 10 simultaneous fingers where the Android device supports them | Peak matches the number of distinct fingers reported by Android, up to ten. |
| Open Android settings, press Home, or disconnect while touching | Contacts clear. A new gesture works after the session or video surface comes back. |
| Change resolution or FPS, then repeat the corner test | The new session starts fresh and normalized coordinates still cover the full screen. |
| In the same session, reposition the virtual monitor left of or above the primary display | Input still lands on the virtual monitor. Reopen the grid after the Windows display change. |
| Repeat over USB accessory, ADB, and Wi-Fi | Each transport supports independent touch input while displaying video. |

If Settings reports **Code 52**, Windows found the driver package and blocked its signature under kernel signing policy. Check the current status with `addi-host.exe --touch-status`. A Microsoft-signed package is required for normal deployment under that policy. [Microsoft Code 52 documentation](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/cm-prob-unsigned-driver).

If the Settings status reports an association error, run `tools\addi-touch-check.exe --list` while the stream is active. It prints Windows pointer devices, their mapped monitors, contact capacity, and physical range. The addiDisplay preview reports ten contacts and approximately 25,730 × 15,672 HIMETRIC. Windows **Tablet PC Settings > Setup** provides a manual way to verify or repair association. Reconnect after a mapping change. [Microsoft digitizer display mapping](https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/digitizer-display-mapping).

To remove the preview driver, pause the stream and run `tools\uninstall-touch.ps1` in an administrator PowerShell session. It uses the touch installation receipt to check the device and driver package. Turn off **Enable native touch** in Settings to return to video-only sessions.
