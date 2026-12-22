---
layout: guide
title: "Build from source"
section: Development
order: 14
description: "Compile the desktop application with Qt 6 and CMake."
---

## Requirements

- **CMake** 3.16 or higher
- **Qt 6** 6.10.1 or higher (Concurrent, Core with matching private headers, Gui, Network, Svg, Widgets and Xml components. On Debian-based systems the private headers are in `qt6-base-private-dev`)
- **C++17** compatible compiler
- **Git** (for version information)

## Clone and configure

```sh
git clone --recursive https://github.com/vaibhavpandeyvpz/apkstudio.git
cd apkstudio
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DQHEXVIEW_BUILD_EXAMPLE=OFF
```

For an existing checkout, run `git submodule update --init --recursive` first. If CMake cannot locate Qt, add `-DCMAKE_PREFIX_PATH=/path/to/Qt/6.10.1/macos` to the configure command, replacing the path with your Qt kit.

## Compile and run

```sh
cmake --build build --config Release
```

| Platform | Application |
| --- | --- |
| Windows | `build/bin/Release/ApkStudio.exe` |
| Linux | `build/bin/ApkStudio` |
| macOS | `build/bin/ApkStudio.app` |

To build the regression suite, follow [Testing](testing.html). Keep the matching Qt runtime on the search path.

## Package a release

For distribution use `windeployqt` on Windows, `linuxdeploy` with its Qt plugin on Linux or `macdeployqt` on macOS.

[CI](https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/.github/workflows/ci.yml) builds and runs the full CTest suite on Windows, Linux and macOS for pushes and pull requests to `master`. Each runner uploads test results. Linux also produces a coverage report.

[CD](https://github.com/vaibhavpandeyvpz/apkstudio/blob/master/.github/workflows/cd.yml) builds release packages with tests disabled. Push a new tag or run CD manually and enter the release tag for the selected ref. The release publishes after all three packages are ready.
