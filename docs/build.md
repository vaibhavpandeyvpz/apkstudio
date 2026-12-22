---
layout: guide
title: "Build and deploy"
section: In the IDE
order: 8
description: "Rebuild a project, choose a signing key and deploy to a connected device."
---

Select the decoded project in the toolbar. You only need a device for installation or launch. Click **Build** to review build options. Use its dropdown for a clean rebuild, signed build, deployment or build settings. APK Studio prompts you to save modified project files before building.

## Options and presets

Choose **Project → Build APK** to start from the default options or a clean rebuild. You can force recompilation, enable debugging, skip bitmap optimization and supply extra arguments. Double-quote values containing spaces. **Save as…** creates or replaces a named preset in local settings. The last preset and options used for a build are remembered per project. One-time edits leave saved presets unchanged.

## Output paths

**Output APK** previews the destination. By default the filename comes from `apkFileName` in `apktool.yml` under `dist`, with the project name as a fallback. Use `-o "out/My build.apk"` or `--output` to choose a different path. Relative paths start at the project root. A successful build replaces the chosen file and selects it in the project tree when available. A failed build leaves the previous APK intact.

## Sign and install

For a local test, leave **Settings → Signing → Keystore** empty to use the default debug key. To use your own key, browse to the keystore or choose **Generate…**, then check the alias and passwords. Use **Build and sign** in the toolbar menu to produce a signed APK without installing it.

Use **Project → Build, sign and install…** (Ctrl+Shift+B) to choose build options and a device. Save any pending project edits when prompted. APK Studio signs the new build using your configured key or the default debug key, saves a new signed APK in `dist` and installs it on the selected device. Existing outputs are preserved. This command manages the output path, so omit `-o` and `--output` from extra arguments.

To launch the app and follow its logs, choose **Project → Build and run** (Ctrl+F10). Select the target in [Device manager](devices.html) before starting.

## Monitor or cancel a task

The green status bar control shows the current task stage and elapsed time, even when **Console** is hidden. Select it to reopen the live log or use its stop button to cancel. The moving bar indicates activity when the tool provides no exact percentage. **Settings → Appearance → Reduce motion** keeps the bar still. You can continue editing while a task runs. Saves to the project are paused until the task finishes. Choose **Cancel** to stop the tool and skip subsequent steps. Files already written may remain on disk.

Open a reported source location from Console to inspect an error. When a build succeeds, use **Reveal in folder**, **Copy path** or **Sign**. Signed results offer **Install**. The information icon on the status bar opens the notification history.

## Manufacturer frameworks

If decoding requires manufacturer resources, use **Project → Install framework** to install the matching framework APK. Choose the same tag when decoding a project that uses a tagged framework.

**Project → Framework cache…** lists the default cache shared by projects. Refresh the list after changing the scope, then review the selection before confirming removal. Apktool 3 supports untagged, tagged and all frameworks. Apktool 2 clears the entire cache. Reinstall custom frameworks as needed through **Project → Install framework**.
