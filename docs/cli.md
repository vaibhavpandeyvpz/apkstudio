---
layout: guide
title: "Command line"
section: Reference
order: 11
description: "Automate inspection, project builds and device transfers with JSON output."
---

Use `ApkStudio --cli --help` for the full command list. On Windows use `ApkStudio-cli.exe` without the `--cli` prefix. Commands write JSON results to stdout, send progress and errors to stderr and return a nonzero status on failure. Choose new paths for exports.

Replace `SERIAL` with the ADB serial and `PACKAGE_ID` with the application ID. Run the examples individually. Signing and deployment use your configured tools.

## Use with an agent

The [APK Studio agent skill](https://github.com/vaibhavpandeyvpz/apkstudio/tree/master/skills/apkstudio) includes CLI and [MCP](mcp.html) workflows. Copy the entire `skills/apkstudio` folder, including its `references` directory, into your agent's skills directory. In Codex the default destination is `~/.codex/skills/apkstudio/`. Keep the APK Studio executable available on `PATH` or tell the agent where it is installed.

Try asking “Use `$apkstudio` to compare these two APKs. Report changes in permissions, SDK levels and signing certificates without installing either app.”

## Read a package from a device

```sh
ApkStudio --cli apps SERIAL
ApkStudio --cli apps SERIAL --system
ApkStudio --cli pull SERIAL PACKAGE_ID ./exported
ApkStudio --cli inspect ./exported
```

## Work with split packages

```sh
ApkStudio --cli extract bundle.apks ./parts
ApkStudio --cli install SERIAL ./exported
ApkStudio --cli merge combined.apk ./exported
```

## Decode and build

```sh
ApkStudio --cli decode app.apk ./project
ApkStudio --cli build ./project --sign
ApkStudio --cli dex-open classes.dex ./bytecode
ApkStudio --cli dex-build ./bytecode rebuilt.dex
```
