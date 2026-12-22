---
layout: guide
title: "Testing"
section: Development
order: 15
description: "Run the regression suite, check coverage and regenerate the Android fixtures."
---

## Run locally

Install Qt with Qt Test and the components listed in the [build instructions](source.html). Keep the Qt runtime and its platform plugins on the search path. Run from the repository root.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --config Release --parallel 3
ctest --test-dir build -C Release --no-tests=error --output-on-failure --output-junit results.xml
```

Use `ctest --test-dir build -C Release -N` to list test entries. Each Qt test executable contains multiple cases. The detailed results, including Qt skips, are in `build/Testing/Temporary/LastTest.log`.

## Integration dependencies

The basic tests use the checked-in [Studio Hello fixtures](https://github.com/vaibhavpandeyvpz/apkstudio/tree/master/tests/fixtures/hello). To include all tool integrations, set these variables before running CTest.

| Variable | Value |
| --- | --- |
| `JAVA_HOME` | A JDK with Java and keytool. CI uses JDK 21. |
| `ANDROID_HOME` | Android SDK with platform tools and build tools, including apksigner |
| `APKSTUDIO_APKTOOL` | Absolute path to the Apktool JAR |
| `APKSTUDIO_SIGNER` | Absolute path to the signing tool JAR |
| `APKSTUDIO_MCP_SDK` | Absolute path to the installed Node.js MCP SDK package, with Node.js on PATH |

[CI](https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/.github/workflows/ci.yml) installs the SDK dependencies and [checks the tool downloads](https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/tests/prepare-ci.mjs) against SHA-256 digests. It runs all CTest entries on each OS, fails on an empty suite or skipped Qt cases, and uploads JUnit XML and the CTest log. The separate [release workflow](https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/.github/workflows/cd.yml) builds with testing disabled.

## Test coverage

| Suite | What to check when adding a feature |
| --- | --- |
| CommandLineHelp and WorkflowTests | CLI entry point, JSON output, invalid arguments, existing destinations, archive extraction, DEX round trips, keystore generation, signing failures, split merging and output verification |
| DeviceTests | Device states, selection, file picker, app inventory and metadata, user changes, permission failures, partial transfers and split installation. A separate ADB fixture process accepts only scripted requests. |
| ProcessTests | Android binary parsing, device output, tool arguments, missing executables, build artifacts, snapshots and error recovery |
| ApplicationTests | Application edits, resource handling, invalid project data and backup handling |
| AssociationTests | Launch routing, APK and bundle inspection, and platform-specific registration helpers |
| EditorTests and InterfaceScale | Navigation, editing, search, diagnostics, resources, settings, tasks, cancellation and layout at multiple scale factors |
| McpTests | Local HTTP, protocol errors, tool schemas, workspace commands and independent Node.js client workflows |

To measure application line coverage with GCC, add `-DAPKSTUDIO_COVERAGE=ON` to the test configuration in a fresh build directory. After CTest, run the gcovr command from CI. The report covers C++ implementations under `sources/` compiled into ApkStudioCore. It excludes the entry point, platform Objective-C++, generated code and dependencies.

Native OS dialogs, actual default-app registration, physical device and bootloader transitions, and remote tool updates still need separate validation. For opt-in live device transfers, follow [the MCP test instructions](mcp.html#verification) with a disposable emulator and the signed test APK.

## Regenerate the Android fixtures

The [sample](https://github.com/vaibhavpandeyvpz/apkstudio/tree/master/tests/fixtures/hello) is a standalone Android activity with a tap counter, a vector icon, a layout and English and Spanish strings. It requests no permissions. Its package is `studio.fixture.hello` and its version code is 7.

Set `ANDROID_HOME` to an SDK with Android platform 36 and build tools 36.0.0. Put a JDK and Python 3.10 or newer on PATH. Supply [bundletool 1.18.3](https://github.com/google/bundletool/releases/tag/1.18.3) as the sole argument.

```sh
python tests/fixtures/hello/generate.py /path/to/bundletool-all-1.18.3.jar
```

The generator compiles resources and Java sources, produces DEX bytecode, aligns and signs `hello.apk` and validates `hello.aab`. It keeps the temporary signing key outside the repository and discards it afterward. Regeneration changes the signing certificate, so use a fresh emulator for installation tests. Update both artifacts alongside any source changes. Neither artifact is an application resource or release asset.
