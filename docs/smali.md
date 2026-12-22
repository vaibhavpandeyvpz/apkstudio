---
layout: guide
title: "Smali navigation"
section: In the IDE
order: 5
description: "Trace a method, look up resources and review changes across DEX folders."
---

Open a `.smali` file and use **Navigate** or right-click in the editor. Completion is also available under **Edit**.

**Navigate → Go to launcher activity** opens the launcher's Smali class, following activity aliases. If there are multiple launchers, choose one from the list. If the source is unavailable, APK Studio opens the manifest declaration.

## Find a declaration

For `Lpkg/Example;->run(I)V`, place the cursor on `Example` to look up the class or on `run` to look up that exact overload. Searches include unsaved edits and skip comments and quoted strings. Member lookup walks superclasses and interfaces in the project. Inherited references count toward the declaring member. Overrides and overloads keep separate counts. External library definitions are available only when their Smali sources are present.

Hover over a class, method or field to see its declaration and location. Click the reference count above a declaration to browse its uses. Toggle these hints under **View → Smali reference counts**. Counts include unsaved changes and refresh in the background.

## Trace calls and inheritance

For the call hierarchy, place the cursor on a method name or inside its body. Expand a caller or callee to follow further calls. Recursive paths stop at the repeated method. The hierarchy resolves inherited calls and marks alternative implementations of virtual and interface calls as **Possible**. The actual receiver is determined at runtime. Reflective calls are outside the scope of this view.

## Read related Java

**Switch Java / Smali** uses the project's Java sources when available. If Java is missing, the configured decompiler can generate a temporary read-only preview from the current Smali buffer. Java sources can be stale after edits. If a method has no unique signature match, navigation opens the class. **Class structure** includes the outer class, nested classes, fields, methods and indexed direct subclasses.

## Inspect registers and resources

Hover over an instruction for operand help or a register for its inferred type and debug name. Register hints use nearby instructions and can be incomplete at branch targets. Toggle inline register and resource hints with **View → Editor hints**. Line notes are stored locally and move with edits in the open document. Notes on Smali declarations also follow their symbol when the file is reloaded. Save the file to persist moved positions.

Place the caret on a resource ID, XML reference or resource constant and choose **Navigate → Go to resource** or **Find resource usages**. Hover for a value or supported image preview. Searches include open edits and direct references in XML, Smali and Java. Dynamic lookups can be missed. Save changes to resource definitions to refresh the catalog.

## Edit and complete code

The editor pairs parentheses, braces and quotes. Type an opening delimiter over a selection to wrap it. Square brackets wrap selections but a single `[` stays open for array descriptors such as `[I`.

Type a class prefix such as `Lpkg/` or a member prefix such as `Lpkg/Example;->`. Suggestions include classes across DEX folders and filter members by instruction and static or instance access. Accept with Enter or Tab, or dismiss with Escape.

## Diagnose errors

Diagnostics check declarations, labels, register bounds, argument word counts (including wide parameters), return and result instructions, and field access. Checks against project declarations refresh as edits are processed. Rebuild to run the full assembler.

## Rename a private member

Save Smali changes before renaming. Constructors, native methods and non-private members are excluded. Review reflective calls, native code and generated Java separately. Applying a rename replaces the last project backup.

See the [Smali shortcuts](shortcuts.html#smali) for definitions, calls, fixes and refactoring.
