---
layout: guide
title: "Resource manager"
section: In the IDE
order: 7
description: "Review translations, preview assets and apply changes across configurations."
---

Select a decoded project and choose **Project → Resource manager**. Save any open changes when prompted.

## Edit strings and colors

- **Strings** shows one column per existing configuration. Double-click an editable cell to change its value or add a missing translation. **Translation issues** filters for missing cells and different formatting placeholders. Check styled strings in the XML editor.
- **Colors** shows swatches for simple values and local color references. Enter a reference or use **Pick color**.

## Preview assets and check uses

- **Drawables, layouts and fonts** groups previews by resource folder. Choose a font and enter sample text. XML previews approximate common layouts, shapes and vector paths. Custom views, device-specific styles and complex drawables may look different on Android.
- **Uses** opens a matching location in XML or Smali. **No references** filters by direct references found during the scan. Dynamic lookups may be missing and large scans can be partial. Review results before removing anything.

## Import and export

**Export** saves visible table rows as JSON. Each resource has a map of qualifiers, with an empty key for the default. **Import** stages matching edits from this format. In the gallery, select multiple assets to export, keeping the `res/` folders. Import a folder with matching paths to replace raster images. Edit XML and nine-patch files separately.

## Undo a batch

Use **Apply** to review the files and confirm the changes. This uses the same single backup as Application properties. Use **Application properties → Restore last change** to revert the latest batch.
