# Command-line workflows

## Locate the executable

Probe the user's installation with help. Replace example paths with the actual executable.

| Platform | Help command |
| --- | --- |
| Windows PowerShell, extracted ZIP | `& 'C:\Tools\APK Studio\ApkStudio-cli.exe' --help` |
| macOS, installed app | `"/Applications/APK Studio.app/Contents/MacOS/ApkStudio" --cli --help` |
| Linux, executable AppImage | `./ApkStudio-VERSION-x86_64.AppImage --cli --help` |
| Unix build from source | `./build/bin/ApkStudio --cli --help` |

The Windows console executable takes the command directly. On Linux and macOS put `--cli` first. In the recipes below, prepend the corresponding executable and prefix to **each** command.

Java and Apktool are required for decode and rebuild. Signing also needs Uber APK Signer. Check **Settings → Binaries**. When tool paths have not been saved, `APKSTUDIO_APKTOOL` and `APKSTUDIO_SIGNER` can point to the corresponding JARs. Check `JAVA_HOME` or Java on `PATH`. For certificate checks, set `ANDROID_HOME` to an Android SDK containing Build Tools. Device commands need ADB.

## Capture results

Help prints text. Other successful commands emit a UTF-8 JSON object on stdout. Capture stderr separately for progress and diagnostics. Check the exit code before parsing. An absent or malformed response is an error. There is no JSON switch or persistent CLI session.

```powershell
$cli = 'C:\Tools\APK Studio\ApkStudio-cli.exe'
$raw = & $cli inspect 'C:\work\Studio Hello.apk'
if ($LASTEXITCODE -ne 0) { throw 'APK Studio inspection failed' }
$report = $raw | ConvertFrom-Json -ErrorAction Stop
$report.apks | Select-Object file, package, versionCode, launcher, verificationError
if ($report.validation) { Write-Warning $report.validation }
```

```sh
studio='./ApkStudio-VERSION-x86_64.AppImage'
"$studio" --cli inspect "./Studio Hello.apk"
```

## Inspect or compare packages

```text
inspect app.apk
inspect bundle.apks
inspect ./parts
inspect base.apk config.en.apk config.arm64_v8a.apk
```

- A folder supplies top-level APKs. Multiple arguments describe **one set**. To compare releases, inspect each release separately and match rows by `package` and `split`. Compare version codes, SDK levels, permissions, launcher, ABIs, byte counts and certificates. Distinguish unavailable data from a confirmed empty list.
- Read `apks[]` and top-level `validation` even on exit 0. Each row can include `file`, `name`, `package`, `versionName`, `versionCode`, `split`, `kind`, `launcher`, `architectures`, `permissions`, `dex`, `bytes`, `contents` and signing details.
- The base has an empty `split`. Empty `validation` means the set passed the package, version, unique split, base and verified certificate checks. Device compatibility and completeness require separate checks.
- `sha256` is the **signing certificate fingerprint**. For a file checksum, hash the APK separately. Read `verificationError` and `signing` before classifying a package. An unsigned rebuild and missing verification tools can both cause validation warnings. Never infer tampering from a missing fingerprint.
- For detailed compiled resource or method queries, use [MCP inspection](mcp.md). Use the desktop inspector for `.aab` files. The CLI archive reader looks for embedded APKs.

## Decode, change and rebuild

```text
decode ./original.apk "./new project"
build "./new project"
build "./new project" --sign
```

1. Choose a nonexistent child folder. After decode, check `output` for `apktool.yml` and the expected sources.
2. Make the requested scoped change. For a translation, locate the key in the correct `res/values-*/` configuration. Preserve XML escaping, placeholders and styled spans. Review the diff. Use [project workflows](projects.md) for live buffers or multi-file identity changes.
3. Choose **one** build command. Plain `build` creates an unsigned APK and can replace the default output in `dist/`. `build --sign` rebuilds and signs with the configured key or default debug key and chooses an unused signed output path. Check key expectations before signing a distribution build. Neither command installs.
4. Read `output` from the successful result. Inspect that file. A previous APK can survive a failed build, so selecting the newest file from `dist/` is unreliable. For a resource edit, verify the changed configuration in the compiled resource table.

For a nonzero exit, start with the first actionable stderr diagnostic. Check the project root, tool settings, installed frameworks and write access before changing files. For an existing APK that only needs signing, use the IDE or [MCP on a copy](projects.md).

## Extract or merge splits

```text
extract ./app.apks ./new-parts
inspect ./new-parts
merge ./combined.apk ./new-parts/part-1.apk ./new-parts/part-2.apk
```

Extraction takes one split archive (`.apks`, `.apkm` or `.xapk`) and a new folder. It returns `output` and writes only APKs under generated names. Choose files for the merge using `file` and `split` from inspection. Part numbers do not identify the base.

Use `merge NEW_APK INPUT...` only when a single signed artifact is requested. Choose exactly one base and compatible configuration splits with the same package, version code and verified certificate. Reject conflicting configurations. Feature modules need the original set. A folder or archive passes every part, so supply explicit APK paths when variants coexist. Merging rebuilds and signs with the configured signing setup. Inspect the returned `output` and compare its identity and certificate. To install an existing compatible set directly, see [devices](devices.md).

## Round-trip one DEX file

```text
dex-open ./classes.dex ./new-bytecode
dex-build ./new-bytecode ./rebuilt.dex
```

Use a standard DEX file up to 512 MiB. Keep the workspace's `.apkstudio-dex` marker and `smali/` tree intact. Save the requested edits before converting back. Each command returns `output`. Building requires a new `.dex` destination and produces exactly one DEX. Reopen it with `dex-open` into a second fresh folder and check the affected declarations. This leaves the containing APK unchanged.

See [device workflows](devices.md) for `apps`, `pull` and `install`.
