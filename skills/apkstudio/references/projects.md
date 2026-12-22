# Project workflows in the IDE

Use the [MCP job protocol](mcp.md#handle-direct-replies-jobs-and-errors) throughout. Wait for each job's result. Examples show tool names and argument objects. Replace paths, symbols, IDs and revisions with values from the actual project.

## Open the right project

- For a new decode use `apk_decode {"path":"/work/hello.apk","output":"/work/hello","smali":true,"resources":true}`. Set `java:true` for additional Java output. Set `snapshot:true` only when the user wants a local Git repository and initial commit. Review `warnings` even on success.
- For an existing folder, skip decoding. Use `project_open {"path":"/work/hello"}` with the actual root. Check `buildable` and `workspace_state.activeProject`. A general folder is useful for editing. An APK build requires `apktool.yml`.
- Wait until `workspace_state.indexing` is false before interpreting missing results. Recheck the active project after switching tabs, a context change or a long task. Review `tabs[].modified` before any project-wide operation.

## Trace a launcher or a method

1. Call `manifest_launchers {}`. Distinguish the launcher `name` from the resolved `target` for an alias. If more than one launcher is present, report the choices or follow the specific one requested.
2. Locate the declaration with `smali_lookup`. For example, `studio.fixture.hello.MainActivity` maps to `Lstudio/fixture/hello/MainActivity;`. Use the returned descriptor verbatim to avoid confusing overloads.

```text
smali_lookup {"mode":"symbols","symbol":"onCreate","limit":20}
smali_lookup {"mode":"definition","symbol":"Lstudio/fixture/hello/MainActivity;->onCreate(Landroid/os/Bundle;)V"}
```

3. For the chosen symbol use `references`, `callers` or `callees` as appropriate. For class relationships use `parents`, `children` or `implementations`. Check reported paths and lines in the editor. Static calls can have multiple possible runtime implementations.
4. If no symbol appears, check that Smali was decoded, that you selected the correct project and that indexing finished. Use `project_search` for a single-line literal including unsaved edits. Do not treat a missing static match as proof of no runtime use.

## Change a string or edit code

```text
project_resources {"query":"app_name","limit":20}
resource_uses {"key":"@string/app_name"}
project_search {"query":"@string/app_name","caseSensitive":true}
project_files {"query":"strings.xml"}
```

- Select the exact `key`, `config` and source `path`. Review uses before changing a shared string. For a translated label, edit only the requested locale. For a general display-name change, prefer the properties preview below. Check `incomplete` on resource results.
- `editor_open` accepts a project-relative or absolute `path` and optional one-based `line`. Confirm the returned path. Stop for a non-text editor or `readOnly:true`. `editor_outline {}` lists symbols in the active file.
- `editor_read` takes a one-based starting `line` and a `count` up to 2,000. Use its exact `path` and `revision`. Offsets for `editor_select` and `editor_replace` are **document-wide, zero-based UTF-16 code units**, with an exclusive end. Use the returned selection offsets when editing a verified selection. For a search hit in a partial read, include the preceding lines and their line breaks. Count each editor newline as one unit. Never split a surrogate pair.
- For example, if the complete active buffer is `hello` followed by a newline and `world`, changing the first word uses the following sequence. The example assumes the buffer has no unrelated unsaved work.

```text
editor_open {"path":"notes.txt"}
editor_read {"line":1,"count":2}
editor_replace {"path":"/work/hello/notes.txt","revision":"READ_REVISION","start":0,"end":5,"text":"changed"}
editor_read {"line":1,"count":2}
editor_save {"path":"/work/hello/notes.txt","revision":"NEW_REVISION"}
```

Check that the intended range still contains the original text before replacement. Use the **new revision** after each edit. Verify the updated text before saving and `modified:false` afterward. Saving writes the whole buffer, including unrelated edits. If that would exceed the request, leave it unsaved and explain. On a stale revision or disk conflict, re-read the active document and compare the external change before retrying. Never force a save by bypassing the IDE.

For a new file use `project_create` with a relative `path` and `text`. For a new directory use `directory:true`. For an authorized rename, close only the intended, saved tab with `tab_select` using its `id` and `close:true`. Then use `project_manage` with `operation:"rename"`, relative `path`, matching `confirm` and relative `destination`. Verify the new entry in `project_files`. The separate `trash` operation also requires the exact original path.

## Preview a label, icon, package ID or version change

```text
application_properties {"mode":"read"}
application_properties {"mode":"preview","label":"Studio Hello Demo","versionCode":"8"}
```

Read the current `package`, `settings` and `backup`. Only include the intended fields. Version and SDK fields are strings. Use an absolute image path for `icon`. The `package` input requests an ID change, which can affect XML and Smali across the project. Review native code, reflection and external integrations separately.

For a preview request, **stop after reporting the proposed files and warnings**. If the scope covers applying the change, confirm the project and current ID still match, then repeat the reviewed fields with `mode:"apply"` and `confirm` equal to the **current** package ID.

```text
application_properties {"mode":"apply","label":"Studio Hello Demo","versionCode":"8","confirm":"studio.fixture.hello"}
```

Read the properties again to verify the resulting values. The apply response can contain the pre-edit identity. Inspect the actual diff and check launcher or translation overrides. APK Studio retains one local project backup. For a requested rollback, check `backup` and use `mode:"restore"` with the current package ID in `confirm`. Stop if intervening file edits conflict. Rebuild after a restore if a refreshed artifact is needed.

## Build and verify

1. Check `problems_list {}` and retry while `checking` is true. Review relevant errors. Resolve unsaved work within scope before submitting a build.
2. Use `project_build {"mode":"build"}` for unsigned output, `{"mode":"sign"}` for a signed rebuild or `{"mode":"install","serial":"SERIAL"}` for an explicitly requested build, sign and install. The latter does not launch the app. See [devices](devices.md).
3. To sign an existing APK without rebuilding, work on a disposable copy. `apk_sign` modifies the file **in place** and requires `path` and `confirm` to contain the same absolute path. Check **Settings → Signing** for the intended key.
4. Inspect the returned `output` with `package_inspect`. Verify changed strings through `apk_contents` with `view:"resources"` and manifest changes with `view:"xml"`. If deployment fails after signing, check the job error and Console before repeating a build or install.
