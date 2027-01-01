# APK Studio

[![CI](https://github.com/vaibhavpandeyvpz/apkstudio/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/vaibhavpandeyvpz/apkstudio/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/vaibhavpandeyvpz/apkstudio)](https://github.com/vaibhavpandeyvpz/apkstudio/releases/latest)

APK Studio is an open-source desktop IDE for inspecting, editing and rebuilding Android apps on Windows, macOS and Linux. It's built with Qt 6.

[Documentation](https://vaibhavpandey.com/apkstudio/) · [Your first APK](https://vaibhavpandey.com/apkstudio/first-apk.html) · [Agent skill](skills/apkstudio/SKILL.md) · [Build from source](https://vaibhavpandey.com/apkstudio/source.html)

[![APK Studio in light and dark themes, showing a project, its manifest and a successful build](docs/assets/screenshot.png)](docs/assets/screenshot.png)

## Highlights

- **Inspect packages** including APKs, split archives, Android App Bundles and DEX files.
- **Navigate Smali** with completion, diagnostics, references and Java previews.
- **Edit resources** including app names, icons, translations and manifest entries.
- **Build, sign and install** from one workspace, then follow the app in Logcat.
- **Manage devices** over ADB or automate tasks with the CLI and local MCP server.

## Install and run

Choose a [direct download](https://github.com/vaibhavpandeyvpz/apkstudio/releases/latest) or install with a package manager.

| Platform | Direct download | Install with a package manager |
| --- | --- | --- |
| Windows x64 | Extract the ZIP and run `ApkStudio.exe`. | `winget install --exact --id VaibhavPandey.APKStudio` or `choco install apkstudio` |
| Windows on Arm | Extract the `arm64` ZIP and run `ApkStudio.exe`. | |
| macOS on Apple silicon | Open the DMG and drag APK Studio into Applications. | `brew install --cask vaibhavpandeyvpz/tap/apk-studio` |
| Linux x64 | Mark the AppImage executable and open it. | Add the [signed APT repository](https://vaibhavpandey.com/apkstudio/install.html#debian-and-ubuntu) or the [Ubuntu 26.04 PPA](https://vaibhavpandey.com/apkstudio/install.html#ubuntu-2604-ppa), then run `sudo apt install apkstudio`. |

1. Let APK Studio download the required tools or select your own in **Settings → Binaries**.
2. Choose **Open APK** to decode a project or **File → Inspect APK or splits** to explore a package.

See the [installation guide](https://vaibhavpandey.com/apkstudio/install.html) for tool paths and file associations.

## License

[GNU Lesser General Public License v3.0](LICENSE) · [Credits](https://vaibhavpandey.com/apkstudio/about.html)
