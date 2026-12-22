---
layout: guide
title: "Troubleshooting"
section: Reference
order: 13
description: "Check the project, tool paths and device state before retrying a failed operation."
---

## Build is unavailable

Open the decoded project root containing `apktool.yml`. A regular folder or an inspector tab has no APK build target. Check the toolbar project selector and wait for any current task to finish.

## Decode or build failed

Open **Console** and read the first tool error. Click a reported source location to jump to it. Check **Settings → Binaries** for missing tools. If the error names a manufacturer framework, [install the matching framework](build.html#manufacturer-frameworks) and retry with the same tag. A previous APK can remain on disk after a failed build. Check the latest task result before installing it.

## Java preview is missing

Verify both Java and JADX in **Settings → Binaries**. A failed Java decompilation can leave a valid decoded project. Open the Smali source if the method has no unique Java match.

## A device is missing or offline

Check the ADB path, the cable or emulator, and the authorization prompt on the device. Run `adb devices -l` with the configured ADB and compare the serial with **Device manager**. Bootloader detection requires Fastboot beside ADB.

## Install failed

Check the device serial, Android version, supported architectures and required splits. An existing app with the same package ID may have a different signing key. Use a separate test device or an emulator if you need to keep the installed app and its data.

## Report a problem

Include your OS, APK Studio version, tool versions, steps and the relevant Console lines in a [GitHub issue](https://github.com/vaibhavpandeyvpz/apkstudio/issues). Remove confidential paths, signing material and private logs. If the same command fails outside the IDE, check the underlying tool's issue tracker as well.
