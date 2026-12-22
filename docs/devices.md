---
layout: guide
title: "Devices and Logcat"
section: In the IDE
order: 9
description: "Manage connected devices, installed apps, transfers and live logs."
---

Start an emulator or connect a device with USB debugging enabled. Approve the debugging request on the device for your computer.

Open **View → Device manager** (Alt+6), the Android icon in the sidebar, or **Device → Device manager** in the toolbar. No open project is required. APK Studio looks for ADB in **Settings → Binaries**, on PATH and in the Android SDK. The pane monitors ADB while visible. If Fastboot is installed beside ADB, it also checks for bootloader devices.

Select a serial to see the model and Android version when available. Right-click to copy the serial. **Use for builds** remembers the selection for deployment. Unavailable actions are disabled until the device is ready.

## Manage installed apps

- **Installed apps** opens a window for the selected serial and active Android user. Filter by **All apps**, **User installed** or **System apps**. Sort by package, state, version or install date. Select an app for its name, icon, update time, APK count and base size. Right-click to copy the package name or base APK path. Refresh after changing Android users.
- Selecting an app loads its name and icon in the background. APK Studio temporarily pulls the selected base APK (up to 96 MiB) and keeps the preview in memory until you refresh or close the window. Large apps, inaccessible packages and unsupported icon formats may show a generic icon. APK Studio reads names and raster icons directly from compiled resources when available.
- **Pull APKs** saves the base and installed splits in a new folder. **Inspect** opens the package inspector without modifying the device. Launch an app directly or confirm force stop, disable, enable or uninstall. Uninstall removes the user-installed app and its data for the active Android user. Android may restrict these operations. System apps cannot be uninstalled here.

## Browse and transfer files

- **Browse files** opens a separate file explorer for the selected device. Expand folders in place, double-click a folder to enter it or press Ctrl+L to enter a path. Use Alt+Up for the parent folder and F5 to refresh. The toolbar and context menu offer transfers, path copying, folder creation, renaming and confirmed deletion of files, links or empty folders. The explorer uses the device shell's existing permissions and updates when you select another device.
- **Push files** sends one or more local files to a device folder. Matching file names are replaced.
- **Pull files** saves selected device files locally. Double-click folders to browse or enter a path and choose **Go**. For multiple files, choose a destination without conflicting names.

## Install, open a shell or reboot

- **Install APK** lets you choose a local package and install it on the selected device.
- **Open shell** starts an interactive ADB session in a separate terminal window.
- **Reboot** asks you to confirm the device and mode. Available modes depend on the connection and device support.

Transfers, installs and reboot requests use the background task controls in Console. Cancelling a task cannot undo a completed transfer or a reboot already requested.

## Filter Logcat and trace crashes

Select an online device in **Device manager** and click **Logcat**, or choose an installed app and click **Logcat** to filter by package. **Project → Build and run** uses the selected build settings and device, then opens logs for the launched package. A successful launch request does not guarantee the app stays running.

Choose a package or toggle **Project** to follow the active decoded project. Combine priority, tag, PID or process name, and text or regular expression filters. Process matching is best effort, especially for short-lived processes. Expand a crash and double-click a stack frame to open matching Smali in a decoded project. A source line is used when debug information is available.

Logcat keeps up to 5,000 lines in memory. **Pause** freezes the view while collection continues. **Clear** only clears local messages. **Export** writes the filtered lines. **Stop** ends the stream. Logs can contain private information, so check them before sharing.

## Capture a screen or recording

**Device info** shows system, CPU, memory, storage, display and battery details. **Screenshot** previews a capture before saving the full PNG. **Record screen** captures an MP4 for up to three minutes. Choose **Stop and save** to finish early. Device and Android restrictions apply. If the transfer fails, check the reported temporary device path.
