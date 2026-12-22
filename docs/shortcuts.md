---
layout: guide
title: "Keyboard shortcuts"
section: Reference
order: 10
description: "Look up default bindings for the workspace, editor, builds and Smali navigation."
---

On macOS, use Command in place of Ctrl. To change a binding, open **View → Customize workspace**. Review conflicts before saving.

## Workspace and editor

| Shortcut | Action |
| --- | --- |
| Ctrl+P | Open files or reveal folders by name or path, including items hidden by the project filter |
| Ctrl+Shift+P | Search available commands |
| Ctrl+Shift+T | Reopen the last closed tab |
| Alt+Left / Alt+Right | Navigate back or forward |
| Ctrl+Shift+F11 | Toggle focus mode |
| Ctrl+F / Ctrl+H | Find or replace in the active editor |
| Alt+Shift+Right / Alt+Shift+Left | Expand or shrink the selection |
| Ctrl+Mouse wheel / Ctrl+0 | Zoom the editor or restore the configured font size |
| Ctrl+Shift+F | Find text across the selected project |
| Ctrl+Shift+H | Preview and replace checked matches across files |
| Ctrl+N / Ctrl+Alt+R | Create a file or reload the active file from disk |
| Ctrl+G | Go to a line in the active editor |
| Ctrl+\ / Ctrl+Shift+\ | Split the editor to the right or below |
| Ctrl+Shift+[ / Ctrl+Shift+] | Toggle the current fold or unfold all |
| Ctrl+F2 / F2 / Shift+F2 | Toggle a bookmark or go to the next or previous bookmark |
| Ctrl+D | Select a word, then add its next occurrence |
| Ctrl+Alt+Up / Ctrl+Alt+Down | Add a cursor above or below |
| Ctrl+B | Build the selected project |
| Alt+1 / Alt+2 / Alt+3 | Toggle Project, Open files or Outline |
| Alt+4 / Alt+5 / Alt+F12 | Toggle Console, Problems or Terminal |
| Ctrl+, | Open Settings |

## Projects and tool windows

| Shortcut | Action |
| --- | --- |
| Ctrl+Shift+N | Open an APK |
| Ctrl+Tab | Switch between recent editors and tool windows. Repeat to advance, then press Enter |
| F11 | Toggle the centered Zen layout |
| Alt+7 | Toggle Logcat |
| Ctrl+F10 | Build, sign, install, launch and follow logs |
| Alt+6 | Open Device manager |
| Ctrl+Alt+P | Open Application properties |
| Ctrl+Shift+B | Build, sign and install |

## Smali

| Command | Shortcut | What it does |
| --- | --- | --- |
| Switch Java / Smali | Ctrl+Alt+J | Open the matching class and jump to the method when its signature is unique. |
| Related files | Ctrl+Alt+U | Browse the source counterpart, manifest entries, referenced resources and layout usages. |
| Edit line note | Ctrl+Alt+M | Add or edit a local note at the caret. Leave it empty to remove it. |
| Rename private member | Shift+F6 | Review the declaration and Smali references before renaming a private method or field. |
| Complete Smali | Ctrl+Space | Suggest local instructions and labels, project classes and inherited members. |
| Toggle line comment | Ctrl+/ | Add or remove `#` on the current line or selected lines. |
| Type hierarchy | Ctrl+Alt+T | Browse parents, interfaces, subclasses and implementers. |
| Smali diagnostics | Ctrl+Shift+M | Filter issues and jump to the affected line. |
| Call hierarchy | Ctrl+Alt+H | Explore callers and callees and open the exact invocation. |
| Go to symbol | Ctrl+Shift+O | Filter the current file's class, fields and methods. |
| Go to definition | F12 | Jump to a class or member declaration in the open project. |
| Find references | Shift+F12 | List uses of a class or member in the open project. |
| Peek definition | Ctrl+F12 | Inspect a definition without leaving the current editor. |
| Quick fix | Alt+Enter | Insert a missing `.end method`, remove a stray one or remove invalid register declarations in abstract or native methods. |
