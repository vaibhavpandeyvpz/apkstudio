---
layout: guide
title: "Package inspector"
section: Getting started
order: 3
description: "Read an APK, split archive, Android App Bundle or DEX file before deciding what to edit."
---

Use **File → Inspect APK or splits** to select APKs or an `.apks`, `.apkm` or `.xapk` archive. You can also inspect a package from the Open APK dialog before decoding it. APK Studio reads the binary manifest, resources and DEX files directly. Set `ANDROID_HOME` to an Android SDK with Build Tools for signature checks and as a fallback for metadata. APK Studio also looks beside SDK Platform Tools.

Open one or more files from the desktop or pass their paths on the command line. APKs open the decompile dialog. Split archives (`.apks`, `.apkm`, `.xapk`) open the package inspector. Smali files open in the editor and DEX files start a workspace import. Android App Bundles (`.aab`) open in a read-only inspector for archive contents, DEX code and strings. Bundle generation and decoding Protocol Buffer resources are outside this view.

## Compare packages

Inspection opens in an editor tab and loads in the background. Inspect another APK in a separate tab and use **Float** to compare them side by side. **Return inspector to editor** puts the same view back. Local inspector tabs remember filters, selected entries and scroll positions across sessions. Temporary APKs pulled from a device stay available while their tab is open and are excluded from session restoration.

Select an APK to inspect it without creating a project. The inspector caches decoded resources, DEX indexes and Java previews in memory. Reopening a file after its size or modification time changes loads a fresh copy.

## Inspector tabs

| Tab | What you can do |
| --- | --- |
| Overview | Check the package, version, launcher, SDK levels, permissions, architectures and size breakdown. |
| XML | Select the compiled manifest or another XML file. Type a query and press Enter to move between matches. |
| Resources | Filter the resource table by ID, type, name, configuration or value. Double-click an XML path to open it. |
| Contents | Explore the archive by path, preview assets, or open XML and DEX files. |
| Search | Find text in the manifest, resources, classes and strings across DEX files. Double-click to open a result. Refine searches that reach 5,000 results. |
| DEX | Choose a DEX file, filter classes and select a field or method. Browse instructions by offset or open the Java preview for a method. |
| Strings | Filter the selected DEX string pool. Double-click a direct `const-string` use to jump to that instruction. A string can also appear in metadata without a direct use. |
| Signing | Review signature schemes, signer details, key information and certificate fingerprints. Verification needs Java and the SDK verifier. |

## Follow a resource or method

Right-click a compiled resource ID in XML to show its resource table entries. Double-click a resource path to inspect XML or preview the asset. **DEX → Open Smali** looks for the selected class and method in open decoded projects, preferring the active project.

In **DEX → Java**, APK Studio runs the configured JADX tool on the selected class and displays the method matching the selected signature. The result is a read-only approximation. Some synthetic or renamed methods have no matching preview.

## Export, install or merge splits

Check the base and the splits appropriate for your device to install them together, or export selected APKs. Archive extraction copies APKs only. It skips expansion files and does not automatically choose variants.

**Merge and sign** rebuilds compatible configuration splits with Apktool and the configured signer. It checks the package, version and certificate before merging. Feature modules and conflicting resources are unsupported. The output uses your signing key and may not install over the original app. Keep the original APK set.

## Edit a standalone DEX file

**File → Open DEX** creates a Smali workspace from one standalone DEX file. Edit the Smali and use **Build DEX** to write a new file. This workflow requires Apktool and Java.
