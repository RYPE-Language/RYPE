# Install RYPE

The installers are per-user builds. Keep your own projects outside the install folder. Setup files are under `target/installers/` in a packaged checkout.

| System | Installer | Requirements |
| --- | --- | --- |
| Windows x86_64 | `RYPE-Setup-windows-x86_64.exe` | Visual Studio C++ x64 tools, Windows SDK, .NET Framework 4.8 |
| Windows ARM64 | `RYPE-Setup-windows-arm64.exe` | Visual Studio C++ ARM64 tools, Windows SDK, .NET Framework 4.8.1 |
| Linux x86_64 or ARM64 | `RYPE-Setup-linux.tar.gz` | System C17 compiler and development headers |
| macOS Intel or Apple Silicon | `RYPE-Setup-macos.tar.gz` | Xcode Command Line Tools |

## Windows

1. Double-click the matching installer and choose **Install RYPE**. These builds are unsigned. Setup runs under your account and checks the local toolchain by building a program that uses SDL3.
2. Choose **Open terminal** or reopen your terminal. Restart an already running editor before using its integrated terminal.
3. Run `rype --version` and `where.exe rype`. The installed executable is `%LOCALAPPDATA%\Programs\RYPE\bin\rype.exe`. If another copy comes first, remove the old RYPE path from your account's PATH or choose the installed executable directly.

If setup cannot find MSVC or the SDK, use Visual Studio Installer to add **Desktop development with C++**, the appropriate MSVC architecture tools and a Windows 10 or 11 SDK. Rerun setup after changing the toolchain. No files from the build computer's Visual Studio environment are needed.

### Create a controller app

From your projects directory, run `rype new ControllerApp`. Add the following section to `ControllerApp/RYPE.toml`.

```toml
[dependencies]
Gamepad = "rype:gamepad"
```

Start `ControllerApp/src/main.ryp` with `using RYPE.gamepad.controller::true;`. See the [button names and polling example](../docs/GAMEPAD.md). Build and run with `rype run ControllerApp`. Native Windows builds using the module copy SDL3 and its license beside the output. A runtime supplied by your project is kept.

To try the supplied example in a separate directory from PowerShell, use a fresh destination.

```powershell
Copy-Item -Recurse "$env:LOCALAPPDATA\Programs\RYPE\Examples\Gamepad" .\GamepadDemo
rype run GamepadDemo -- 100
```

### Repair or remove

Run the installer again to repair the files and refresh toolchain detection. Use **Settings → Apps → Installed apps → RYPE → Uninstall** to remove the package and the user PATH entry that setup added. Close programs using the toolchain first. Repair and removal manage the bundled examples as well as the compiler files. Keep edits in your own projects.

## Linux and macOS

Extract the archive and run `sh ./install.sh` on Linux or `sh ./Install.command` on macOS from the extracted folder. Run as a regular user. Each installer builds for the current CPU and tests the compiler before updating the user's shell profile. Install SDL3 separately to use controllers. See the [Unix guide](unix/README.md) for supported shells, removal and native builds.

## Source packages

All installers include the package helper. See [RYPE packages](../docs/PACKAGES.md) for a local example, publishing on GitHub Packages and version pinning.

## Build the installers

Rebuild the [compiler](../CLI.md#build-the-compiler) first. The Windows packaging script checks the pinned SDL3 development archive. Use `-FetchSDL` to obtain the archive when absent. Windows ARM64 packaging uses Zig. From the checkout root in PowerShell, run the relevant commands.

Build the separate package helper with Go 1.25 or later. It uses the standard library and runs without a Go installation on the destination computer.

```powershell
.\installer\build-packages.ps1
.\installer\windows\build.ps1 -FetchSDL
.\installer\windows\test.ps1
.\installer\windows\build.ps1 -Arch arm64 -RebuildArm64
wsl.exe --exec sh installer/unix/package.sh
```

The Windows test uses the real x64 package, a temporary directory and an isolated registry key. It verifies install, repair, command lookup in a new process, application builds with and without gamepad input, source package builds and restores, and removal.
