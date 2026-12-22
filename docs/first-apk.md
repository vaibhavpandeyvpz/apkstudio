---
layout: guide
title: "Your first APK"
section: Getting started
order: 2
description: "Inspect a package, change its display name and check the rebuilt APK."
---

Use an APK you own or have permission to modify. Keep the original and choose a new folder for the project. For a small example, use [Studio Hello](https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/tests/fixtures/hello/hello.apk), the sample app included with the tests.

## Inspect the original

Choose **File → Inspect APK or splits**, select the APK and open **Overview**. Note its package ID and version. In **XML**, open `AndroidManifest.xml` and find `android:label`. A value such as `@string/app_name` points to a resource.

## Decode a project

Choose **Open APK** (Ctrl+Shift+N), select the original APK and choose a new **Output folder**. Leave **Resources** and **Smali** checked. Select **Decompile** and follow its progress in **Console**.

## Change the app label

1. Choose **Project → Application properties** and open **General**.
2. Change the default display name to **Studio Hello Demo**. Leave the package ID unchanged. A translation or launcher override can take precedence on a device.
3. Review the files under **Apply** and confirm the changes. Open the changed string resource in **Project** to check the new value.

## Build and check the result

Select the project in the toolbar, choose **Build APK** from the Build menu and confirm the settings. In **Console**, choose **Reveal in folder**. Inspect the new APK and search for the new name in **Resources**. Check that its package ID still matches the original.

To run the app on a test device, follow [Build and deploy](build.html). An APK signed with a different key cannot update an installed copy with the original signature.

## Reopen a project

Use **File → Open folder** (Ctrl+O on Windows) to browse and edit a directory and its subfolders. To rebuild an Apktool project, select the root folder containing `apktool.yml`, or choose **File → Open Apktool project** and select that file. Build is disabled for folders without `apktool.yml`.

## Decode options

In **Open APK**, expand **Decode options** to omit debug information, skip assets, decode just the manifest from resources, keep broken resources or limit parallel jobs. Smali decoding is independent of manifest decoding. DEX scope and resource resolution choices follow the detected Apktool version.

Enable **Decompile with JADX** to configure Java output. Use **JADX arguments** for extra flags and double-quote values containing spaces. The **Apktool arguments** field applies only to decoding. If JADX fails after decoding succeeds, the project still opens with a warning.

## Start a Git snapshot

For a new output folder, **Create a local Git repo and initial commit** records the decoded project before editing. This option is off by default and requires Git on `PATH` with a configured author name and email. APK Studio adds local exclusions for `/build/` and `/dist/` in `.git/info/exclude`, preserves `.gitignore` and never pushes the commit. If the snapshot fails, the project still opens. Check the console for details.
