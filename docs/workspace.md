---
layout: guide
title: "Workspace and editor"
section: In the IDE
order: 4
description: "Open projects, organize editors and search across files without losing your place."
---

Drop an APK, a folder or a file into the window. The welcome screen lists up to six recent projects. Right-click one to open its folder, copy its path or remove it from the list. Delete removes the selected entry and leaves its files intact.

## Tabs and panels

Use the left toolbar or **View** to toggle panels. Single-click a project file to preview it. Double-click or start editing to keep it open. A dot marks unsaved changes. Right-click a tab to pin it, split the view or close other unpinned tabs. Middle-click a tab to close it.

Drag a tab to reorder it or drop it near an editor edge to split the view. Click the file path below the editor to browse parent folders, sibling files and symbols. When you reopen APK Studio, it restores your projects, expanded folders, pinned tabs, cursor and scroll positions, folds and split layout.

## Quick open

Press Ctrl+P and type part of a filename or path. Recent files rank higher. Click a scope or press Ctrl+Tab to switch scopes without clearing the query.

| Example | Search scope |
| --- | --- |
| `manifest` | Files and folders in the project |
| `@onCreate` | Symbols in the current file |
| `#onCreate` | Smali symbols across the project |
| `:42` | Line 42 in the editor |
| `>Build` | Available commands |

Use the arrow keys or Page Up and Page Down to move through results. Press Enter to choose a result or Esc to cancel.

## Editing and navigation

- Click the left edge of the line number area to bookmark a line. Use the arrows to collapse or expand a section. Matching brackets highlight at the cursor. **View** controls indentation guides and the clickable minimap.
- Use **View → Split right** or **Split below** to keep a file visible while you switch tabs. Both views of the same file share edits, undo history and folds. Choose **Close split** to return to one view.
- Alt-click to add or remove cursors. Type, paste or delete at all cursors together. Press Esc to return to a single cursor.
- Filter **Outline** to navigate the active document. Open **Problems** to check the selected project's Smali, XML and JSON files, including unsaved edits. Filter by file name or message and press Enter to open the selected problem, or double-click a result.

## Files and external changes

Right-click in **Project** to create a file, rename it or move it to the trash. Unmodified tabs reload after an external change. If you have local edits, APK Studio preserves them and asks before overwriting a different disk version.

Text files containing invalid UTF-8 or embedded NUL bytes open in the hex editor. If an open text file becomes unreadable or changes to binary data on disk, the editor keeps the open copy and warns you.

## Find and replace across files

The **Find in files** panel groups matches by file as you type. Use the arrow keys to preview a match in the editor and Enter to open it.

In **Replace in files**, select a match to preview its line and uncheck files or individual matches to exclude them. Replacement text is literal even with a regular expression search. **Replace checked** saves closed files after confirmation. Open tabs keep the replacements as unsaved edits with one undo step per file.

Search skips closed files over 64 MiB and reports how many it skipped. It stops at 100,000 matches or 32 million characters of matching lines. If results are incomplete, narrow the search before replacing.

## Terminal

**Terminal** runs a persistent, line-oriented shell. Use Up and Down for command history. Ctrl+C in the input with no selection stops the shell. **Restart** starts a session in the selected project folder. Full-screen terminal programs require an external terminal.

## Customize the workspace

Use **View → Customize workspace** to search keyboard shortcuts, change or clear a binding, and choose which toolbar and status bar controls are visible. Resolve conflicting bindings before saving. **Restore defaults** resets the pending choices. Frequently used commands move up in the command palette.

Drag a tool window by its title to dock it on another edge or group it with another panel. Use its pop-out button to float or dock it. **View → Reset panel layout** restores the initial arrangement. **Settings** filters categories as you type. **Appearance** offers system, light and dark themes, four accent choices and two densities.

Use **Settings → Appearance** to preview the theme, accent, editor font, density and whitespace display before saving. Enable **Reduce motion** to disable animated scrolling and transitions. Select **Tools** in the status bar to check versions or configure paths.

See all [keyboard shortcuts](shortcuts.html).
