---
layout: guide
title: "Installation"
section: Getting started
order: 1
description: "Install APK Studio with WinGet, Chocolatey, Homebrew or APT, or download the app directly."
---

Choose one method for your system. For direct downloads, select the file for your platform under **Assets** on the [latest release](https://github.com/vaibhavpandeyvpz/apkstudio/releases/latest). The source archives are for [building from source](source.html).

## Windows

On Windows x64, use WinGet or Chocolatey, or download the ZIP. On Windows on Arm, download the `arm64` ZIP.

### WinGet

```powershell
winget install --exact --id VaibhavPandey.APKStudio
```

### Chocolatey

Open PowerShell as administrator and run the install command.

```powershell
choco install apkstudio
```

### Portable ZIP

Extract the entire Windows ZIP into a folder you can keep. Start `ApkStudio.exe` from that folder. Keep the DLLs and plugin folders beside it.

## macOS

On Apple silicon, install with Homebrew.

```sh
brew install --cask vaibhavpandeyvpz/tap/apk-studio
```

For a direct install, open the DMG and drag **APK Studio** into **Applications**. Launch it from there before setting file associations.

## Linux

Linux packages support x64 (amd64). Choose one APT source to get updates through your system's package manager, or use the standalone AppImage.

### Debian and Ubuntu

Add the [signed APT repository](https://github.com/vaibhavpandeyvpz/packages#debian-and-ubuntu) once. This checks the signing key and limits its use to this repository. If you already added it for Hooman, skip to the install command.

```sh
base=https://github.com/vaibhavpandeyvpz/packages/releases/download/apt
key=$(mktemp) &&
  curl -fsSL "$base/vaibhavpandey.gpg" -o "$key" &&
  echo "a266d564444e3f875f4defa54632d02b8096084b312ffafb15b484225f79d822  $key" | sha256sum -c - &&
  sudo install -Dm644 "$key" /etc/apt/keyrings/vaibhavpandey.gpg &&
  rm -f "$key" &&
  echo "deb [signed-by=/etc/apt/keyrings/vaibhavpandey.gpg] $base ./" | sudo tee /etc/apt/sources.list.d/vaibhavpandey.list &&
  sudo apt update
```

Install APK Studio.

```sh
sudo apt install apkstudio
```

### Ubuntu 26.04 PPA

On Ubuntu 26.04, you can use the [APK Studio PPA](https://launchpad.net/~vaibhavpandeyvpz/+archive/ubuntu/apkstudio) instead of the shared repository.

```sh
sudo add-apt-repository ppa:vaibhavpandeyvpz/apkstudio
sudo apt update
sudo apt install apkstudio
```

### AppImage

Download the `.AppImage` file, mark it executable in your file manager and open it. In a terminal, replace the example filename with the one you downloaded.

```sh
chmod +x ApkStudio-Linux-x64.AppImage
./ApkStudio-Linux-x64.AppImage
```

For releases with a matching `.zsync` file, you can use [AppImageUpdate](https://github.com/AppImageCommunity/AppImageUpdate) to update the installed AppImage. The updater fetches the `.zsync` file for you.

## Set up tools

On first launch, let APK Studio download the tools you need or point **Settings → Binaries** at your existing installations. Select **Tools** in the status bar to check detected versions.

| Task | Tools |
| --- | --- |
| Decode or rebuild an APK, open a DEX file | Java and Apktool |
| Preview Java source | Java and JADX |
| Sign a build | Java and Uber APK Signer |
| Check package signatures | Java and Android SDK Build Tools |
| Connect a device or emulator | ADB from Android SDK Platform Tools |
| Save an initial project snapshot | Git on `PATH` with a configured author |

You can [inspect a package](inspector.html) before setting up a device. These guides cover the development branch. If a control is missing, check the [release notes](https://github.com/vaibhavpandeyvpz/apkstudio/releases) for your version.

In **Settings → Binaries**, select the Java executable, or leave the field blank to check `JAVA_HOME` and then `PATH`. For JADX 1.5.3, use Java 11 or newer. On Windows, select `bin\java.exe` from your Java installation and `bin\jadx.bat` from the JADX distribution. Enter paths without surrounding quotes, even when they contain spaces. Saving settings refreshes the tool versions.

## File associations

On first launch, choose whether to open Android files with APK Studio. **Not now**, Escape and closing the prompt dismiss it permanently. Go to **Settings → File associations** at any time to set up or refresh your choices, including after moving a portable installation.

- **Windows** — Click **Choose defaults in Windows** to register APK Studio for your account. In Default Apps, select APK Studio or search for a file extension and confirm the default.
- **macOS** — Move APK Studio to Applications, select extensions and confirm the system prompts. You can also use Finder’s **Get Info → Open with → Change All**.
- **Linux** — Select extensions and install the launcher. Leave all boxes clear to install just the launcher. This uses `update-mime-database`, `update-desktop-database` and `xdg-mime` for your desktop account.

## Update your tools

**Help → Check for tool updates…** compares detected versions against public releases for Apktool, JADX, Uber APK Signer, Android Platform Tools and the Microsoft OpenJDK build in the installed Java feature line. Choose individual upgrades or **Select all**, then **Install selected**. If an upgrade fails, retry it or skip to the next selected tool. APK Studio stages each upgrade separately, checks the SHA-256 digest when supplied and verifies the tool version before switching paths. Previous installations remain available. Use the release link for tools marked **Manual download**.

Daily background checks are enabled by default. Turn them off under **Settings → Binaries → Updates**. Checks request public release information from GitHub, Google and Microsoft. Project files, local paths and installed version numbers stay on your computer.
