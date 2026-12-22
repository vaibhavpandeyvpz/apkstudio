<h1 align="center">
  <a href="http://www.vaibhavpandey.com/apkstudio/">
    <img src="https://raw.githubusercontent.com/vaibhavpandeyvpz/apkstudio/master/resources/icon.png" alt="APK Studio" height="192px">
  </a>
  <br>
  APK Studio
</h1>

Open-source, cross platform [Qt6](https://www.qt.io/) based IDE for reverse-engineering [Android](https://android.com/) application packages. It features a friendly IDE-like layout including code editor with syntax highlighting support for \*.smali code files.

[![APK Studio in light and dark themes, showing the Studio Hello manifest, project tree and successful APK build](resources/screenshot.png)](resources/screenshot.png)

<p align="center">
  <a href="https://github.com/vaibhavpandeyvpz/apkstudio/actions">
    <img src="https://github.com/vaibhavpandeyvpz/apkstudio/actions/workflows/ci.yml/badge.svg?branch=master" alt="CI status">
  </a>
  <a href="https://github.com/vaibhavpandeyvpz/apkstudio/releases/latest">
    <img src="https://img.shields.io/github/release/vaibhavpandeyvpz/apkstudio.svg" alt="Release">
  </a>
  <a href="https://github.com/vaibhavpandeyvpz/apkstudio/releases">
    <img src="https://img.shields.io/github/downloads/vaibhavpandeyvpz/apkstudio/total.svg" alt="Downloads">
  </a>
  <a href="https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/LICENSE">
    <img src="https://img.shields.io/github/license/vaibhavpandeyvpz/apkstudio.svg" alt="License">
  </a>
</p>

### Features

- Cross platform, run on **Linux**, **Mac OS X** & **Windows**
- Decompile/recompile/sign & install APKs
- **Automatic tool download & installation** - APK Studio can automatically download and install required tools (Java, Apktool, JADX, ADB, Uber APK Signer)
- **Framework support** - Install and use manufacturer-specific framework files (e.g., HTC, LG, Samsung) with optional tagging for decompiling and recompiling APKs
- **Command-line APK opening** - Open APK files directly from the file system via "Open with" context menu or command-line arguments
- **Extra apktool arguments** - Provide additional command-line arguments (e.g., `--force-all`, `--no-res`) for decompile and recompile operations
- **Smali editing** - Get project-wide completions and Smali diagnostics directly in the editor
- **Smali navigation** - Browse symbols, jump to definitions, find references and follow calls across DEX folders
- **Build presets** - Save named build options and reuse them across projects
- **Framework cache** - Preview and clear cached frameworks with confirmation
- **Tool updates** - Check for upgrades and install selected tools from Help
- **Java source options** - Choose JADX deobfuscation, show inconsistent code or pass additional JADX arguments
- **Optional Git snapshot** - Start tracking changes from the first decode of a new project
- **Search functionality** - Quick search in open files and project tree to find items by name
- Built-in code editor (\*.java; \*.smali; \*.xml; \*.yml) w/ syntax highlighting
- Built-in viewer for image (\*.gif; \*.jpg; \*.jpeg; \*.png) files
- Built-in hex editor for binary files
- **Dark/Light theme support** - Native Qt 6 theming with system integration

### Downloads

Please head over to [Releases](https://github.com/vaibhavpandeyvpz/apkstudio/releases) page for downloading.

**Note:** APK Studio can automatically download and install required tools (Java, Apktool, JADX, ADB, Uber APK Signer) on first launch. If you prefer to use your own installations, you can configure them in Settings.

### File associations

On first launch, choose whether to open Android files with APK Studio. **Not now**, Escape and closing the prompt dismiss it permanently. Go to **Settings → File associations** at any time to set up or refresh your choices, including after moving a portable installation.

- **Windows** — Click **Choose defaults in Windows** to register APK Studio for your account. In Default Apps, select APK Studio or search for a file extension and confirm the default.
- **macOS** — Move APK Studio to Applications, select extensions and confirm the system prompts. You can also use Finder’s **Get Info → Open with → Change All**.
- **Linux** — Select extensions and install the launcher. Leave all boxes clear to install just the launcher. This uses `update-mime-database`, `update-desktop-database` and `xdg-mime` for your desktop account.

Open one or more files from the desktop or pass their paths on the command line. APKs open the decompile dialog. Split archives (`.apks`, `.apkm`, `.xapk`) open the package inspector. Smali files open in the editor and DEX files start a workspace import. Android App Bundles (`.aab`) open in a read-only inspector for archive contents, DEX code and strings. Bundle generation and decoding Protocol Buffer resources are outside this view.

### Workspace

Drop an APK, a folder or a file into the window. The welcome screen lists up to six recent projects. Right-click one to open its folder, copy its path or remove it from the list. Delete removes the selected entry and leaves its files intact. Use the left toolbar or **View** to toggle panels. Single-click a project file to preview it. Double-click or start editing to keep it open. A dot marks unsaved changes. Right-click a tab to pin it, split the view or close other unpinned tabs. Middle-click a tab to close it.

Drag a tab to reorder it or drop it near an editor edge to split the view. Click the file path below the editor to browse parent folders, sibling files and symbols. When you reopen APK Studio, it restores your projects, expanded folders, pinned tabs, cursor and scroll positions, folds and split layout.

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

On macOS use Command in place of Ctrl. Quick open supports fuzzy file names and prioritizes recent files. Click a scope above the search box or press Ctrl+Tab to keep your query while switching between files, symbols, lines and commands. Page Up and Page Down move through longer lists. You can also start with `@` for symbols in this file, `#` for project Smali symbols, `:` followed by a line number to jump to that line, or `>` for commands. Use the arrow keys and Enter to choose a result, or Esc to cancel.

Use **Settings → Appearance** to preview the theme, accent, editor font, density and whitespace display before saving. Enable **Reduce motion** to disable animated scrolling and transitions. Select **Tools** in the status bar to check versions or configure paths.

### Workspace customization

Use **View → Customize workspace** to search keyboard shortcuts, change or clear a binding, and choose which toolbar and status bar controls are visible. Resolve conflicting bindings before saving. **Restore defaults** resets the pending choices. Frequently used commands move up in the command palette.

Drag a tool window by its title to dock it on another edge or group it with another panel. Use its pop-out button to float or dock it. **View → Reset panel layout** restores the initial arrangement. **Settings** filters categories as you type. **Appearance** offers system, light and dark themes, four accent choices and two densities.

| Shortcut | Action |
| --- | --- |
| Ctrl+Shift+N | Open an APK |
| Ctrl+Tab | Switch between recent editors and tool windows. Repeat to advance, then press Enter |
| F11 | Toggle the centered Zen layout |
| Alt+7 | Toggle Logcat |
| Ctrl+F10 | Build, sign, install, launch and follow logs |

### Editing and navigation

- Click the left edge of the line number area to bookmark a line. Use the arrows to collapse or expand a section. Matching brackets highlight at the cursor. **View** controls indentation guides and the clickable minimap.
- Use **View → Split right** or **Split below** to keep a file visible while you switch tabs. Both views of the same file share edits, undo history and folds. Choose **Close split** to return to one view.
- Alt-click to add or remove cursors. Type, paste or delete at all cursors together. Press Esc to return to a single cursor.
- Filter **Outline** to navigate the active document. Open **Problems** to check the selected project's Smali, XML and JSON files, including unsaved edits. Filter by file name or message and press Enter to open the selected problem, or double-click a result.

### Working with files

Right-click in **Project** to create a file, rename it or move it to the trash. Unmodified tabs reload after an external change. If you have local edits, APK Studio preserves them and asks before overwriting a different disk version.

The **Find in files** panel groups matches by file as you type. Use the arrow keys to preview a match in the editor and Enter to open it. In **Replace in files**, select a match to preview its line and uncheck files or individual matches to exclude them. Replacement text is literal even with a regular expression search. **Replace checked** saves closed files after confirmation. Open tabs keep the replacements as unsaved edits with one undo step per file. Search skips closed files over 64 MiB and reports how many it skipped. It stops at 100,000 matches or 32 million characters of matching lines. If results are incomplete, narrow the search before replacing.

Text files containing invalid UTF-8 or embedded NUL bytes open in the hex editor. If an open text file becomes unreadable or changes to binary data on disk, the editor keeps the open copy and warns you.

**Terminal** runs a persistent, line-oriented shell. Use Up and Down for command history. Ctrl+C in the input with no selection stops the shell. **Restart** starts a session in the selected project folder. Full-screen terminal programs require an external terminal.

### Opening a decompiled folder

Use **File → Open folder** (Ctrl+O on Windows) to browse and edit a directory and its subfolders. To rebuild an Apktool project, select the root folder containing `apktool.yml`, or choose **File → Open Apktool project** and select that file. Build is disabled for folders without `apktool.yml`.

### Application properties

Open a decoded APK project and choose **Project → Application properties** (Ctrl+Alt+P). The project needs a readable `AndroidManifest.xml` and `apktool.yml`. Save any edited project files when prompted.

- **General** changes the display name, version, SDK settings and launcher. The default name and its translations can be edited separately. Review shared label resources and explicit launcher overrides.
- **Icons and branding** previews PNG, JPEG, WebP or SVG artwork. Generate six launcher densities and optional round, adaptive and monochrome variants. The new icons use separate resource names so existing images remain available elsewhere.
- **Resources** compares configurations, adds missing strings and edits simple values, arrays or individual raster images. Use **Find uses** to check references and **Open source** for styled text, XML drawables and nine-patch artwork.
- **Manifest** lists components, permissions, intent filters and metadata. Double-click a supported declaration to edit it.
- **Package name** updates the application ID, matching XML references and Smali classes across dex folders. Check the preview carefully. Native libraries, reflection and external services can still depend on the original name. Test the rebuilt app before distribution.
- **Network security** shows declared policies, trust anchors and certificate pins. Double-click a row to inspect its source or export a read-only JSON report. Runtime behavior may differ.

**Presets** saves changed name, artwork, version and SDK settings in a local JSON file. Apply these settings to selected open projects with saved files. Package moves, component edits and individual resource changes stay local to the current project.

Review the changed files before **Apply** or **Apply and build**. APK Studio keeps one local backup per project path. **Restore last change** previews the reversal and stops if an affected file has changed since the edit. Rebuild after restoring to refresh the output APK.

### Resource manager

Select a decoded project and choose **Project → Resource manager**. Save any open changes when prompted.

- **Strings** shows one column per existing configuration. Double-click an editable cell to change its value or add a missing translation. **Translation issues** filters for missing cells and different formatting placeholders. Check styled strings in the XML editor.
- **Colors** shows swatches for simple values and local color references. Enter a reference or use **Pick color**.
- **Drawables, layouts and fonts** groups previews by resource folder. Choose a font and enter sample text. XML previews approximate common layouts, shapes and vector paths. Custom views, device-specific styles and complex drawables may look different on Android.
- **Uses** opens a matching location in XML or Smali. **No references** filters by direct references found during the scan. Dynamic lookups may be missing and large scans can be partial. Review results before removing anything.
- **Export** saves visible table rows as JSON. Each resource has a map of qualifiers, with an empty key for the default. **Import** stages matching edits from this format. In the gallery, select multiple assets to export, keeping the `res/` folders. Import a folder with matching paths to replace raster images. Edit XML and nine-patch files separately.

Use **Apply** to review the files and confirm the changes. This uses the same single backup as Application properties. Use **Application properties → Restore last change** to revert the latest batch.

### Navigating Smali

Open a `.smali` file and use **Navigate** or right-click in the editor. Completion is also available under **Edit**.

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

For `Lpkg/Example;->run(I)V`, place the cursor on `Example` to look up the class or on `run` to look up that exact overload. Searches include unsaved edits and skip comments and quoted strings. Member lookup walks superclasses and interfaces in the project. Inherited references count toward the declaring member. Overrides and overloads keep separate counts. External library definitions are available only when their Smali sources are present.

**Switch Java / Smali** uses the project's Java sources when available. If Java is missing, the configured decompiler can generate a temporary read-only preview from the current Smali buffer. Java sources can be stale after edits. If a method has no unique signature match, navigation opens the class. **Class structure** includes the outer class, nested classes, fields, methods and indexed direct subclasses.

Hover over an instruction for operand help or a register for its inferred type and debug name. Register hints use nearby instructions and can be incomplete at branch targets. Toggle inline register and resource hints with **View → Editor hints**. Line notes are stored locally and move with edits in the open document. Notes on Smali declarations also follow their symbol when the file is reloaded. Save the file to persist moved positions.

Place the caret on a resource ID, XML reference or resource constant and choose **Navigate → Go to resource** or **Find resource usages**. Hover for a value or supported image preview. Searches include open edits and direct references in XML, Smali and Java. Dynamic lookups can be missed. Save changes to resource definitions to refresh the catalog.

Save Smali changes before renaming. Constructors, native methods and non-private members are excluded. Review reflective calls, native code and generated Java separately. Applying a rename replaces the last project backup.

Hover over a class, method or field to see its declaration and location. Click the reference count above a declaration to browse its uses. Toggle these hints under **View → Smali reference counts**. Counts include unsaved changes and refresh in the background.

The editor pairs parentheses, braces and quotes. Type an opening delimiter over a selection to wrap it. Square brackets wrap selections but a single `[` stays open for array descriptors such as `[I`.

**Navigate → Go to launcher activity** opens the launcher's Smali class, following activity aliases. If there are multiple launchers, choose one from the list. If the source is unavailable, APK Studio opens the manifest declaration.

Type a class prefix such as `Lpkg/` or a member prefix such as `Lpkg/Example;->`. Suggestions include classes across DEX folders and filter members by instruction and static or instance access. Accept with Enter or Tab, or dismiss with Escape.

Diagnostics check declarations, labels, register bounds, argument word counts (including wide parameters), return and result instructions, and field access. Checks against project declarations refresh as edits are processed. Rebuild to run the full assembler.

For the call hierarchy, place the cursor on a method name or inside its body. Expand a caller or callee to follow further calls. Recursive paths stop at the repeated method. The hierarchy resolves inherited calls and marks alternative implementations of virtual and interface calls as **Possible**. The actual receiver is determined at runtime. Reflective calls are outside the scope of this view.

### Device manager

Open **View → Device manager** (Alt+6), the Android icon in the sidebar, or **Device → Device manager** in the toolbar. No open project is required. APK Studio looks for ADB in **Settings → Binaries**, on PATH and in the Android SDK. The pane monitors ADB while visible. If Fastboot is installed beside ADB, it also checks for bootloader devices.

Select a serial to see the model and Android version when available. Right-click to copy the serial. **Use for builds** remembers the selection for deployment. Unavailable actions are disabled until the device is ready.

- **Installed apps** opens a window for the selected serial and active Android user. Filter by **All apps**, **User installed** or **System apps**. Sort by package, state, version or install date. Select an app for its name, icon, update time, APK count and base size. Right-click to copy the package name or base APK path. Refresh after changing Android users.
- Selecting an app loads its name and icon in the background. APK Studio temporarily pulls the selected base APK (up to 96 MiB) and keeps the preview in memory until you refresh or close the window. Large apps, inaccessible packages and unsupported icon formats may show a generic icon. APK Studio reads names and raster icons directly from compiled resources when available.
- **Pull APKs** saves the base and installed splits in a new folder. **Inspect** opens the package inspector without modifying the device. Launch an app directly or confirm force stop, disable, enable or uninstall. Uninstall removes the user-installed app and its data for the active Android user. Android may restrict these operations. System apps cannot be uninstalled here.
- **Browse files** opens a separate file explorer for the selected device. Expand folders in place, double-click a folder to enter it or press Ctrl+L to enter a path. Use Alt+Up for the parent folder and F5 to refresh. The toolbar and context menu offer transfers, path copying, folder creation, renaming and confirmed deletion of files, links or empty folders. The explorer uses the device shell's existing permissions and updates when you select another device.
- **Install APK** lets you choose a local package and install it on the selected device.
- **Open shell** starts an interactive ADB session in a separate terminal window.
- **Push files** sends one or more local files to a device folder. Matching file names are replaced.
- **Pull files** saves selected device files locally. Double-click folders to browse or enter a path and choose **Go**. For multiple files, choose a destination without conflicting names.
- **Reboot** asks you to confirm the device and mode. Available modes depend on the connection and device support.

Transfers, installs and reboot requests use the background task controls in Console. Cancelling a task cannot undo a completed transfer or a reboot already requested.

### Logcat and device tools

Select an online device in **Device manager** and click **Logcat**, or choose an installed app and click **Logcat** to filter by package. **Project → Build and run** uses the selected build settings and device, then opens logs for the launched package. A successful launch request does not guarantee the app stays running.

Choose a package or toggle **Project** to follow the active decoded project. Combine priority, tag, PID or process name, and text or regular expression filters. Process matching is best effort, especially for short-lived processes. Expand a crash and double-click a stack frame to open matching Smali in a decoded project. A source line is used when debug information is available.

Logcat keeps up to 5,000 lines in memory. **Pause** freezes the view while collection continues. **Clear** only clears local messages. **Export** writes the filtered lines. **Stop** ends the stream. Logs can contain private information, so check them before sharing.

**Device info** shows system, CPU, memory, storage, display and battery details. **Screenshot** previews a capture before saving the full PNG. **Record screen** captures an MP4 for up to three minutes. Choose **Stop and save** to finish early. Device and Android restrictions apply. If the transfer fails, check the reported temporary device path.

### Package inspector and DEX files

Use **File → Inspect APK or splits** to select APKs or an `.apks`, `.apkm` or `.xapk` archive. You can also inspect a package from the Open APK dialog before decoding it. APK Studio reads the binary manifest, resources and DEX files directly. Set `ANDROID_HOME` to an Android SDK with Build Tools for signature checks and as a fallback for metadata. APK Studio also looks beside SDK Platform Tools.

Inspection opens in an editor tab and loads in the background. Inspect another APK in a separate tab and use **Float** to compare them side by side. **Return inspector to editor** puts the same view back. Local inspector tabs remember filters, selected entries and scroll positions across sessions. Temporary APKs pulled from a device stay available while their tab is open and are excluded from session restoration.

Select an APK to inspect it without creating a project. The inspector caches decoded resources, DEX indexes and Java previews in memory. Reopening a file after its size or modification time changes loads a fresh copy.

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

Right-click a compiled resource ID in XML to show its resource table entries. Double-click a resource path to inspect XML or preview the asset. **DEX → Open Smali** looks for the selected class and method in open decoded projects, preferring the active project.

In **DEX → Java**, APK Studio runs the configured JADX tool on the selected class and displays the method matching the selected signature. The result is a read-only approximation. Some synthetic or renamed methods have no matching preview.

Check the base and the splits appropriate for your device to install them together, or export selected APKs. Archive extraction copies APKs only. It skips expansion files and does not automatically choose variants.

**Merge and sign** rebuilds compatible configuration splits with Apktool and the configured signer. It checks the package, version and certificate before merging. Feature modules and conflicting resources are unsupported. The output uses your signing key and may not install over the original app. Keep the original APK set.

**File → Open DEX** creates a Smali workspace from one standalone DEX file. Edit the Smali and use **Build DEX** to write a new file. This workflow requires Apktool and Java.

### Local MCP server

Use **View → MCP server** or **MCP** in the status bar. Choose a free port and click **Start server**. Copy the URL into a client that supports Streamable HTTP, or use **Copy configuration** for clients with an `mcpServers` configuration file.

```json
{
  "mcpServers": {
    "apkstudio": {
      "type": "http",
      "url": "http://127.0.0.1:8765/mcp"
    }
  }
}
```

**Only start the server on a trusted computer.** There is no access token. The listener binds to IPv4 loopback only. Any local process, including processes belonging to other users, can read and modify files, use the current signing configuration, run IDE commands and manage connected devices. Do not forward or proxy the port. APK Studio checks the HTTP host and rejects other browser origins.

Closing the panel leaves the server running. **MCP on** reopens the panel with recent calls and **Stop server**. Stopping disconnects clients and clears the server's job history. Already started IDE tasks remain visible and cancellable in Console. The port is remembered. The server always starts off when you launch APK Studio.

See the [MCP tool guide](docs/mcp.md) for discovery, example calls, background jobs, device operations and integration tests.

### Command line

Use `ApkStudio --cli --help` for the full command list. On Windows use `ApkStudio-cli.exe` without the `--cli` prefix. Commands write JSON results to stdout, send progress and errors to stderr and return a nonzero status on failure. Choose new paths for exports.

```sh
ApkStudio --cli apps SERIAL
ApkStudio --cli apps SERIAL --system
ApkStudio --cli pull SERIAL PACKAGE_ID ./exported
ApkStudio --cli inspect ./exported
ApkStudio --cli extract bundle.apks ./parts
ApkStudio --cli install SERIAL ./exported
ApkStudio --cli merge combined.apk ./exported
ApkStudio --cli decode app.apk ./project
ApkStudio --cli build ./project --sign
ApkStudio --cli dex-open classes.dex ./bytecode
ApkStudio --cli dex-build ./bytecode rebuilt.dex
```

### Building and managing frameworks

Select a project and device in the toolbar. Click **Build** to review build options. Use its dropdown for a clean rebuild, signed build, deployment or build settings. APK Studio prompts you to save modified project files before building.

Choose **Project → Build APK** to start from the default options or a clean rebuild. You can force recompilation, enable debugging, skip bitmap optimization and supply extra arguments. Double-quote values containing spaces. **Save as...** creates or replaces a named preset in local settings. The last preset and options used for a build are remembered per project. One-time edits leave saved presets unchanged.

**Output APK** previews the destination. By default the filename comes from `apkFileName` in `apktool.yml` under `dist`, with the project name as a fallback. Use `-o "out/My build.apk"` or `--output` to choose a different path. Relative paths start at the project root. A successful build replaces the chosen file and selects it in the project tree when available. A failed build leaves the previous APK intact.

Use **Project → Build, sign and install...** (Ctrl+Shift+B) to choose build options and a device. Save any pending project edits when prompted. APK Studio signs the new build using your configured key or the default debug key, saves a new signed APK in `dist` and installs it on the selected device. Existing outputs are preserved. This command manages the output path, so omit `-o` and `--output` from extra arguments.

The green status bar control shows the current task stage and elapsed time, even when **Console** is hidden. Select it to reopen the live log or use its stop button to cancel. The moving bar indicates activity when the tool provides no exact percentage. **Settings → Appearance → Reduce motion** keeps the bar still. You can continue editing while a task runs. Saves to the project are paused until the task finishes. Choose **Cancel** to stop the tool and skip subsequent steps. Files already written may remain on disk.

Open a reported source location from Console to inspect an error. When a build succeeds, use **Reveal in folder**, **Copy path** or **Sign**. Signed results offer **Install**. The information icon on the status bar opens the notification history.

**Project → Framework cache...** lists the default cache shared by projects. Refresh the list after changing the scope, then review the selection before confirming removal. Apktool 3 supports untagged, tagged and all frameworks. Apktool 2 clears the entire cache. Reinstall custom frameworks as needed through **Project → Install framework**.

### Checking for tool updates

**Help → Check for tool updates...** compares detected versions against public releases for Apktool, JADX, Uber APK Signer, Android Platform Tools and the Microsoft OpenJDK build in the installed Java feature line. Choose individual upgrades or **Select all**, then **Install selected**. If an upgrade fails, retry it or skip to the next selected tool. APK Studio stages each upgrade separately, checks the SHA-256 digest when supplied and verifies the tool version before switching paths. Previous installations remain available. Use the release link for tools marked **Manual download**.

Daily background checks are enabled by default. Turn them off under **Settings → Binaries → Updates**. Checks request public release information from GitHub, Google and Microsoft. Project files, local paths and installed version numbers stay on your computer.

### Import options

In **Open APK**, expand **Decode options** to omit debug information, skip assets, decode just the manifest from resources, keep broken resources or limit parallel jobs. Smali decoding is independent of manifest decoding. DEX scope and resource resolution choices follow the detected Apktool version.

Enable **Decompile with JADX** to configure Java output. Use **JADX arguments** for extra flags and double-quote values containing spaces. The **Apktool arguments** field applies only to decoding. If JADX fails after decoding succeeds, the project still opens with a warning.

For a new output folder, **Create a local Git repo and initial commit** records the decoded project before editing. This option is off by default and requires Git on `PATH` with a configured author name and email. APK Studio adds local exclusions for `/build/` and `/dist/` in `.git/info/exclude`, preserves `.gitignore` and never pushes the commit. If the snapshot fails, the project still opens. Check the console for details.

### Configuring Java and JADX

In **Settings → Binaries**, select the Java executable, or leave the field blank to check `JAVA_HOME` and then `PATH`. For JADX 1.5.3, use Java 11 or newer. On Windows, select `bin\java.exe` from your Java installation and `bin\jadx.bat` from the JADX distribution. Enter paths without surrounding quotes, even when they contain spaces. Saving settings refreshes the tool versions.

### Building

#### Requirements

- **CMake** 3.16 or higher
- **Qt6** 6.10.1 or higher (Concurrent, Core with matching private headers, Gui, Network, Svg, Widgets and Xml components. On Debian-based systems the private headers are in `qt6-base-private-dev`)
- **C++17** compatible compiler
- **Git** (for version information)

#### Build Instructions

1. **Clone the repository** (including submodules):
   ```bash
   git clone --recursive https://github.com/vaibhavpandeyvpz/apkstudio.git
   cd apkstudio
   ```

2. **Configure the build**:
   ```bash
   cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
   ```
   
   On macOS, you may need to specify the Qt path:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/Qt/6.10.1/clang_64
   ```

3. **Build the project**:
   ```bash
   cmake --build build --config Release
   ```

4. **Deploy Qt dependencies** (optional, for distribution):
   - **Windows**: Use `windeployqt` from Qt installation
   - **Linux**: Use `linuxdeploy` with Qt plugin to create AppImage
   - **macOS**: Use `macdeployqt` to bundle Qt frameworks

The executable will be located at:
- **Windows**: `build/bin/Release/ApkStudio.exe`
- **Linux/macOS**: `build/bin/ApkStudio` (or `build/bin/ApkStudio.app` on macOS)

#### Regression tests

With Qt Test installed and the Qt runtime on your search path, run:

```bash
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The suite uses the small [Studio Hello app](tests/fixtures/hello) for APK and Android App Bundle tests. See [Testing](docs/testing.md) for integration tools, coverage and how to regenerate the fixtures.

#### CI/CD

[CI](.github/workflows/ci.yml) builds and runs the full CTest suite on Windows, Linux and macOS for pushes and pull requests to `master`. Each runner uploads test results. Linux also produces a coverage report.

[CD](.github/workflows/cd.yml) builds release packages with tests disabled. Push a new tag or run CD manually and enter the release tag for the selected ref. The release publishes after all three packages are ready.

### Credits

- [iBotPeaches](https://github.com/iBotPeaches) for [apktool](https://ibotpeaches.github.io/Apktool)
- [patrickfav](https://github.com/patrickfav) for [uber-apk-signer](https://github.com/patrickfav/uber-apk-signer)
- [skylot](https://github.com/skylot) for [jadx](https://github.com/skylot/jadx)
- [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) team for [linuxdeploy](https://github.com/linuxdeploy/linuxdeploy) and [linuxdeploy-plugin-qt](https://github.com/linuxdeploy/linuxdeploy-plugin-qt)
- [Antonio Davide](https://github.com/Dax89) for [QHexView](https://github.com/Dax89/QHexView)
- [Material Symbols](https://developers.google.com/fonts/docs/material_symbols) for interface icons, bundled under the [Apache License 2.0](resources/material/LICENSE)
- [Surendrajat](https://github.com/Surendrajat) for maintaining project while I couldn't

**Note**: If you encounter any problems, make sure to check **Console** output at the bottom of the IDE to get the output of command which was actually executed by program. Report any issues related to APK Studio [here](https://github.com/vaibhavpandeyvpz/apkstudio/issues) on Github. Please note, an issue with [apktool](http://ibotpeaches.github.io/Apktool/) is not an issue with **APK Studio**. Please verify the context of issue before opening a ticket.

---

##### Disclaimer

Same as [apktool](http://ibotpeaches.github.io/Apktool/), **APK Studio** is neither intended for piracy nor other non-legal uses. It could be used for localizing, adding some features or support for custom platforms, analyzing applications &amp; much more.
