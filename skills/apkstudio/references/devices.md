# Device workflows

Use [CLI invocation rules](cli.md#locate-the-executable) for command suffixes or the [MCP job protocol](mcp.md#handle-direct-replies-jobs-and-errors) for tools. The example package is Studio Hello. Substitute the user's exact package and device serial.

## Establish the target

1. Use `devices_list {}` over MCP or `adb devices -l` with the configured ADB. APK Studio's CLI requires the serial up front. `apps` lists packages, not devices.
2. Match the selected serial, model and intended Android user. Get clarification if more than one device could be the target. ADB app workflows need state `device`. For `unauthorized`, the owner must approve the debugging prompt. For offline or bootloader state, wait for the intended mode before retrying.
3. Recheck after a reconnect or user switch. Installed app queries refer to the active Android user. Keep serials and unrelated package or log data out of shared reports.

## List apps or export a package

Prepend the platform's CLI executable and prefix to each line. Only pull when the user wants a local copy.

```text
apps SERIAL
apps SERIAL --system
pull SERIAL studio.fixture.hello ./new-export
inspect ./new-export
```

The first command returns user-installed apps. `--system` selects system apps only. Read `applications[]` with `package`, `versionCode` and `path`. `pull` returns `folder` and saves the installed base plus splits in a new folder. It does not transfer app data. Inspect the whole set and check package ID, version and validation.

MCP equivalents return jobs. A list query returns paged `items`. An exact package request returns a single row with metadata in `details` and possibly a `warning`.

```text
device_apps {"serial":"SERIAL","kind":"all","query":"studio.fixture"}
device_apps {"serial":"SERIAL","package":"studio.fixture.hello"}
device_pull_package {"serial":"SERIAL","package":"studio.fixture.hello","output":"/work/new-export"}
```

Use the returned `output` to locate the downloaded APKs. Pass explicit file paths to `package_inspect`. For many variants, choose the compatible set using [split selection](cli.md#extract-or-merge-splits).

## Install, launch and verify

1. Confirm the requested device and artifact. Inspect the APK or set before installation. Compare the expected package ID, version, certificate and required variants. A different key can prevent an update. Do not uninstall an app or clear its data to work around an installation failure.
2. Choose a single deployment route. For an existing signed APK use `install SERIAL ./app.apk`. For a compatible set use `install SERIAL ./base.apk ./config.en.apk` with all required parts. Passing a folder or archive installs all APKs it contains. The installer uses replacement mode and can update an existing app.
3. With MCP, use `package_install {"serial":"SERIAL","paths":["/work/app.apk"]}` or [build and install](projects.md#build-and-verify) from a saved project. Do not issue a second install after a successful deploy.
4. Check CLI `device` or MCP `installed` and `serial` for the package-install result. Query the exact installed package again and compare the version. Distinguish a failed version check from a failed install.
5. When the request includes a runtime check, launch and review a bounded log snapshot. For example, submit these MCP jobs in order.

```text
device_app_action {"serial":"SERIAL","package":"studio.fixture.hello","action":"launch"}
device_logs {"serial":"SERIAL","lines":100}
```

A launch request can succeed even if the app exits. Correlate `lines` by timing, package and process, and report only relevant redacted entries. `device_logs` captures the latest 1–500 lines across the device. For live filtering, `device_view` with `view:"logs"` and the serial opens the IDE panel. A queued view does not establish that an app stayed running.

## Transfer a file

Use the device shell's existing permissions. Keep the absolute Android `remote` path separate from the absolute host `path`. For a requested pull, list the remote directory first, select the exact file and use a new local destination.

```text
device_files {"serial":"SERIAL","remote":"/sdcard/Download"}
device_transfer {"serial":"SERIAL","direction":"pull","remote":"/sdcard/Download/demo.txt","path":"/work/copied-demo.txt"}
```

For an authorized push, set `direction` to `push`, use an existing local file, specify the destination file and repeat its exact `remote` value in `confirm`. Existing remote files can be replaced. Verify the destination and size after transfer. Stop on permission errors or an ambiguous destination.

## State-changing actions

- For an explicitly requested stop, enable, disable or uninstall, `device_app_action` requires `serial`, `package`, `action` and `confirm` matching the package. Verify the current user and whether the app is a system app first. Uninstall removes app data and is unavailable for system apps. Verify the resulting state with a fresh list.
- A requested `device_reboot` requires the exact `serial` repeated in `confirm` and an explicit `mode` of `normal`, `bootloader`, `recovery` or `fastboot`. A disconnect is expected. Recheck state with a bounded wait. Never repeat a reboot merely because ADB disconnected.
- For interactive details, screenshots or recording, use `device_view` with the serial and the appropriate `view` from the live schema. Only report a saved capture after verifying the file.
