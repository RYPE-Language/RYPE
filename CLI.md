# RYPE on Windows x64

## Install for your account

Run `RYPE-Setup-windows-x86_64.exe` and choose **Install RYPE**. Setup detects Visual Studio's C++ tools and a Windows SDK, then compiles and runs a small gamepad program before it updates your user PATH. The installed compiler lives in `%LOCALAPPDATA%\Programs\RYPE\bin`. No developer shell is needed after installation.

Use **Open terminal** on the last screen or restart your terminal or editor. From a directory where you keep projects, try the following commands.

```powershell
rype --version
rype new MyApp
rype run MyApp
```

For [gamepad input](docs/GAMEPAD.md), enable the controller module in the manifest and source. The Windows installation includes SDL3. To refresh the C++ tools after updating Visual Studio, rerun setup and choose **Repair RYPE**. To remove it, use **Settings → Apps → Installed apps → RYPE**.

See the [installer guide](installer/README.md) for Windows ARM64, Linux and macOS. The remaining build and PATH steps below are for working from the source checkout.

## Build the compiler

Install the Visual Studio C++ x64 build tools and a Windows SDK. Open an **x64 Native Tools Command Prompt for VS** in the repository root and run these commands.

```bat
if not exist target mkdir target
cl /nologo /std:c17 /O2 /utf-8 /Fotarget\bootstrap.obj /Fetarget\bootstrap.exe bootstrap\BootStrap.c /link /STACK:8388608
target\bootstrap.exe
```

The bootstrap builds `target\release\rype.exe` and checks that two successive compiler stages generate identical C. It saves the MSVC environment in `target\msvc.env`. Keep the executable in this checkout so it can find [BootStrap.c](bootstrap/BootStrap.c) and the runtime. Repeat the commands after changing the compiler or updating Visual Studio.

For [source packages](docs/PACKAGES.md) in a source checkout, use Go 1.25 or newer and run `.\installer\build-packages.ps1 -Targets windows-amd64` in PowerShell. This builds the separate `rype-package.exe` beside the compiler. The installers already include this tool. Ordinary projects with only local or bundled modules use the compiler alone.

## Add RYPE to PATH

From the repository root in PowerShell, add the release directory to the current session.

```powershell
$bin = (Resolve-Path .\target\release).Path
$env:Path = "$bin;$env:Path"
Get-Command rype
rype --help
```

To keep this setting for your Windows account, copy the full path shown by `$bin`. Open **Edit environment variables for your account**, select the user **Path**, choose **Edit** and **New**, and paste that directory. Save and open a new terminal.

## File icons

Run `.\editor\windows\file-icons.ps1` from the repository root in PowerShell to use [RYPE.png](RYPE.png) for `.ryp` and `.ryb` files in Windows Explorer. This applies to your Windows account and keeps your default apps. Run it again after changing the logo, or add `-Uninstall` to remove the icons.

If Explorer still shows an editor icon, right-click a `.ryp` file and choose **Properties → Change**. When Windows offers **RYPE** with your editor's name in parentheses, select it and click **Set default**. This keeps the same editor for double-clicks.

The [VS Code extension](editor/vscode/README.md#file-icons) includes the same logo and an optional icon theme for `RYPE.toml`.

## Commands

| Command | Result |
| --- | --- |
| `rype --version` | Print the compiler version and host architecture |
| `rype new Hello` | Create a new folder with `RYPE.toml` and `src/main.ryp` |
| `rype new Numbers --lib` | Create a library with `src/lib.ryp` and a public `Add` function |
| `rype check Hello` | Check the manifest, layout and source without writing build files |
| `rype compile Hello` | Build `Hello/target/release/RYPE-Output.exe` |
| `rype compile Numbers --package` | Same as `rype package Numbers`. Write a checked source ZIP to `Numbers/target/package/Numbers-0.0.0.0.rypp` |
| `rype use "ghcr:owner/myproject2@1.0.0" Hello` | Restore one declared dependency and its dependencies for offline autocomplete |
| `rype fetch Hello` | Restore the project's packages and pin their contents in `RYPE.lock` |
| `rype compile Hello --target linux-arm64 --name hello` | Build `Hello/target/linux-arm64/release/hello` from Windows |
| `rype emit-c Hello` | Write the generated C and print its path |
| `rype run Examples -- "6 * (5 + 2)"` | Build the calculator, pass one argument and print `42` |
| `rype exports Example.dll` | List public names and argument counts |
| `rype call Example.dll Add 20 22` | Invoke an exported function and print its result |

For libraries with [native exports](integrations/native/README.md), both `compile` and `emit-c` also write `<name>.native.h` next to the generated C. The CLI commands `exports` and `call` use the text interface.

For project commands other than `new`, omit the directory to find the nearest `RYPE.toml` in the current directory or its parents. An explicit directory needs its own manifest. `run` forwards arguments after `--` and returns the program’s exit status.

| Option | Behavior |
| --- | --- |
| `--debug` | Disable optimization and write debug symbols under the profile's `debug` directory. MSVC writes a PDB. |
| `--name "My Tool"` | Override the output basename. A matching executable or library suffix is optional. Paths are rejected. |
| `--exclude Unused` | Omit definitions unreachable from `main`, public DLL exports or explicitly enabled imports. |
| `--lib` | Select library mode for `new`, `check`, `compile` or `emit-c`. MSVC builds produce a DLL and import library. |
| `--target linux-x86_64` | Choose the output platform for `compile` or the destination directory for `emit-c`. |

Combine the first three options in any order with `compile`, `emit-c` or `run`. By default release builds use MSVC `/O2 /Ob3`. Each build runs the frontend and can reuse MSVC output when the generated C and build inputs match the previous build.

## Cross-compile from Windows

Desktop targets use Zig. RYPE checks the absolute path set in `RYPE_ZIG` first. If unset, it looks for `%LOCALAPPDATA%\RYPE\toolchains\zig-x86_64-windows-0.14.1\zig.exe`, then searches `PATH`. To select a different installation, set `$env:RYPE_ZIG = 'C:\tools\zig\zig.exe'` in the current PowerShell session.

| Targets | Runtime | Program | Shared library |
| --- | --- | --- | --- |
| `windows-x86_64`, `windows-arm64` | `windows-gnu` | `hello.exe` | `hello.dll` |
| `linux-x86_64`, `linux-arm64` | Static musl executables by default. Libraries and executables with [native imports](integrations/native/README.md#call-c-from-rype) use glibc | `hello` | `hello.so` |
| `macos-x86_64`, `macos-arm64` | `macos` | `hello` | `hello.dylib` |
| `android-arm64` | Android NDK, API 26, `arm64-v8a` | Host app required | `libhello.so` with `--name libhello` |

The target may also have the CPU first, as in `x86_64-linux`. Either `arm64` or `aarch64` works. RYPE always uses the table's canonical name for `target/<target>/<release|debug>/` and prints the output path on success.

```powershell
rype compile Hello --target x86_64-linux --name hello
rype compile Numbers --target aarch64-macos --lib --name Numbers --debug
```

The second command produces `Numbers/target/macos-arm64/debug/Numbers.dylib`. Run the program or load the library on a compatible host. Files transferred from Windows may need `chmod +x` on Linux and macOS. Only application and library builds support `--target`. Use `emit-c --target` to generate only the C source in that target's directory without invoking Zig.

## Standalone Android hosts

Set `ANDROID_NDK_HOME` (or `ANDROID_NDK_ROOT`) to the absolute Windows directory containing the [Android NDK](https://developer.android.com/ndk/guides/other_build_systems). Use `--lib` or set `Kind = "library"` in the manifest.

```powershell
$env:ANDROID_NDK_HOME = 'C:\Android\Sdk\ndk\27.2.12479018'
rype compile Examples/VR --target android-arm64 --name libRypeVR --exclude Unused
```

This builds `Examples/VR/target/android-arm64/release/libRypeVR.so` and `libRypeVR.native.h`. The shared library uses [16 KB segment alignment](https://developer.android.com/guide/practices/page-sizes). Link it with your Android host, then package the shared library under `arm64-v8a`. App packaging and headset deployment remain with the host. `emit-c --target android-arm64` needs no NDK.

## Projects and imports

Each project needs a root `RYPE.toml` with quoted `Project` and `Version` fields under `[RYPE]`. Keep each setting on one line. Reserve the project name `RYPE` for the compiler. Put UTF-8 `.ryp` files under `src/`. The optional setting `Exclude = "Integrations"` skips that direct subdirectory of `src/`.

Start each caller file with its direct imports. The [calculator](Examples/src/main.ryp) uses the namespace in [its manifest](Examples/RYPE.toml).

```ryp
using RYPE.Math::true;
```

The `true` setting allows access and retains the whole file even with `--exclude Unused`. The `false` setting blocks access from this caller. Module names are case-sensitive. Without `Namespace`, the compiler derives the prefix from `Project`, so `Test Program` becomes `TestProgram`. For `src/utils/Math.ryp`, use `TestProgram.utils.Math` or `TestProgram.Math` if the basename is unique.

## Source packages

To use a published library, add an exact public package address under `[dependencies]`. For a local test, use a relative path to a `.rypp` file.

```toml
[dependencies]
MyProject2 = "ghcr:owner/myproject2@1.0.0"
```

Save the manifest and run `rype use "ghcr:owner/myproject2@1.0.0"` from the project. Copy the value after `=` exactly, including the version. In a trusted VS Code workspace, type `using MyProject2.` to see its modules. Enable a module with `using MyProject2.Externals::true;` to get suggestions for its functions in `Func("…")`.

Run `rype fetch` to restore all packages, or let `rype compile` restore automatically. Commit `RYPE.lock` and keep `target/` ignored. See [creating, sharing and updating packages](docs/PACKAGES.md).

## Optional input modules

Add either or both entries under `[dependencies]` in your manifest. The compiler reads these modules from its local `src` directory. There is no package download.

```toml
[dependencies]
Gamepad = "rype:gamepad"
VR = "rype:vr"
```

| Input | Import in each caller | Runtime |
| --- | --- | --- |
| [Xbox, Nintendo and PlayStation](docs/GAMEPAD.md) | `using RYPE.gamepad.controller::true;` | SDL3 |
| [PCVR and standalone VR](docs/VR.md) | `using RYPE.vr.openxr::true;` | OpenXR host |

The compiler entry point is [src/commands/cli.ryp](src/commands/cli.ryp). Compiler state and built-ins live under `src/core`, parsing under `src/frontend`, binding and identity checks under `src/analysis`, and C generation under `src/backend`. The single [C bootstrap](bootstrap/BootStrap.c) handles process arguments and native toolchains. Only the compiler project reserves `src/gamepad` and `src/vr` for bundled modules. Ordinary projects can use those folder names freely.

## Local libraries

Create sibling projects with `rype new Numbers --lib` and `rype new Calculator`. Append this section to `Calculator/RYPE.toml`. Dependency paths use forward slashes and resolve relative to the declaring manifest.

```toml
[dependencies]
Numbers = "../Numbers"
```

Use the library’s namespace and file name in `Calculator/src/main.ryp`.

```ryp
using Numbers.lib::true;

publ func main( {
    return Func("Add", 20, 22);
})
```

Run `rype run Calculator` to print `42`. Local dependencies compile from source. For a standalone DLL, set `Kind = "library"` under `[RYPE]` or pass `--lib`. See [language syntax](SYNTAX.md) and [host language integrations](integrations/README.md).

## Verify the checkout

Run these checks in PowerShell from the repository root. The example DLL call should print `42`. See the [example projects](Examples/) for types, references, memory, binary files and the bytecode VM.

```powershell
rype check
rype check Examples
$dll = rype compile integrations/example --lib --name Example
rype exports $dll
rype call $dll Add 20 22
.\tests\language.ps1
.\tests\aggregates.ps1
.\tests\scope.ps1
.\tests\variants.ps1
.\tests\devices.ps1
.\tests\gamepad.ps1
.\integrations\native\test.ps1
.\integrations\native\test-imports.ps1
node editor/vscode/pack.js
.\editor\vscode\test.ps1
rype compile Bytecode --name bytecode --exclude Unused
.\benchmarks\reader\test.ps1
# Optional SDK checks
.\tests\gamepad.ps1 -SDL3 C:\SDK\SDL3
.\tests\vr.ps1 -OpenXRInclude C:\OpenXR-SDK\include -WithAndroid
```
