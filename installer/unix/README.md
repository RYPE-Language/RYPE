# RYPE for Linux and macOS

Each installer builds the compiler locally for x86_64 or ARM64. It includes the self-hosted C output, runtime, package tool, gamepad and VR modules, and a gamepad example. Installation works offline and needs no Go toolchain.

## Install

Run as your regular user. On Linux, install a C17 compiler, libc development headers and standard command-line utilities. On macOS use the Xcode Command Line Tools. You can set `CC` to an alternative compiler executable.

Extract the archive for your OS. In a terminal inside the extracted directory, run the matching command.

```sh
# Linux
sh ./install.sh

# macOS
sh ./Install.command
```

The installer builds and tests the compiler before placing it under `$HOME/.local/share/rype`. It adds one PATH entry to the login and interactive files for Bash or Zsh, or to `.profile` for sh. It does not modify symlinked shell files. For manual configuration, pass `--no-path`. Open a new terminal or run the export command below.

```sh
export PATH="$HOME/.local/share/rype/bin:$PATH"
rype --version
rype new Hello
rype run Hello
```

## Try a controller

Install SDL3 using your platform's package manager. Make `libSDL3.so.0` on Linux or `libSDL3.dylib` on macOS available to the dynamic loader. Copy the example to a fresh project directory.

```sh
cp -R "$HOME/.local/share/rype/examples/Gamepad" MyGamepad
rype run MyGamepad -- 100
```

## Share a library

```sh
rype new Shared --lib
cp "$(rype package Shared)" Shared.rypp
rype new Consumer
```

`rype package Shared` prints the path to the archive in `Shared/target/package/`. The alternative `rype compile Shared --package` produces the same file. Add a relative archive path or a public GitHub Container Registry version to `Consumer/RYPE.toml`.

```toml
[dependencies]
Shared = "../Shared.rypp"
```

To prepare one dependency and its own dependencies, pass the exact value on the right side of the declaration.

```sh
rype use "../Shared.rypp" Consumer
```

From anywhere inside the project, including `Consumer/src`, run `rype use "../Shared.rypp"` instead. RYPE finds the nearest `RYPE.toml` and resolves the path relative to that file. Add `using Shared.lib::true;` at the top of `Consumer/src/main.ryp`.

Use `rype fetch Consumer` to restore all declared packages. Builds restore packages automatically. `rype check` stays offline and uses previously fetched packages. See `$HOME/.local/share/rype/docs/PACKAGES.md` for publishing and version locking.

## Commands and removal

These installers target the current OS and CPU. Use `new`, `check`, `compile`, `package`, `use`, `fetch`, `emit-c`, `run`, `exports` and `call`. Native builds accept `--lib`, `--name`, `--debug` and `--exclude Unused`. Native libraries use `.so` on Linux and `.dylib` on macOS. Cross-compilation with `--target` is available in the Windows CLI.

Rerun the installer to update the package. Keep your own projects outside the installation directory. To remove the tools and the installer’s PATH lines, run the uninstaller and reopen your terminal.

```sh
"$HOME/.local/share/rype/uninstall.sh"
```

## Build packages from this repository

After rebuilding the Windows compiler, run `./installer/build-packages.ps1` in PowerShell to build both architectures of each package tool. Then run `sh installer/unix/package.sh` from a POSIX shell at the repository root, or `wsl.exe --exec sh installer/unix/package.sh` in PowerShell. This writes `RYPE-Setup-linux.tar.gz` and `RYPE-Setup-macos.tar.gz` to `target/installers/`. The generated C is taken from `target/release/rype.c`.
