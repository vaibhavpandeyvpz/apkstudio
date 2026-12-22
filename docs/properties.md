---
layout: guide
title: "Application properties"
section: In the IDE
order: 6
description: "Change the display name, launcher, icons, manifest or package ID in a decoded project."
---

Open a decoded APK project and choose **Project → Application properties** (Ctrl+Alt+P). The project needs a readable `AndroidManifest.xml` and `apktool.yml`. Save any edited project files when prompted.

## Review project settings

- **General** changes the display name, version, SDK settings and launcher. The default name and its translations can be edited separately. Review shared label resources and explicit launcher overrides.
- **Icons and branding** previews PNG, JPEG, WebP or SVG artwork. Generate six launcher densities and optional round, adaptive and monochrome variants. The new icons use separate resource names so existing images remain available elsewhere.
- **Resources** compares configurations, adds missing strings and edits simple values, arrays or individual raster images. Use **Find uses** to check references and **Open source** for styled text, XML drawables and nine-patch artwork.
- **Manifest** lists components, permissions, intent filters and metadata. Double-click a supported declaration to edit it.
- **Package name** updates the application ID, matching XML references and Smali classes across dex folders. Check the preview carefully. Native libraries, reflection and external services can still depend on the original name. Test the rebuilt app before distribution.
- **Network security** shows declared policies, trust anchors and certificate pins. Double-click a row to inspect its source or export a read-only JSON report. Runtime behavior may differ.

## Reuse changes with presets

**Presets** saves changed name, artwork, version and SDK settings in a local JSON file. Apply these settings to selected open projects with saved files. Package moves, component edits and individual resource changes stay local to the current project.

## Apply and restore

Review the changed files before **Apply** or **Apply and build**. APK Studio keeps one local backup per project path. **Restore last change** previews the reversal and stops if an affected file has changed since the edit. Rebuild after restoring to refresh the output APK.
