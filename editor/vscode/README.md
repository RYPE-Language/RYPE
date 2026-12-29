# RYPE for VS Code

Use **Extensions: Install from VSIX…** in the Command Palette and select
`rype-vscode-0.9.0.vsix`. Open the project folder containing `RYPE.toml` and
edit a `.ryp` file in `src`.

## File icons

The extension supplies the RYPE logo for `.ryp` source and `.ryb` bytecode
in light and dark themes. To show the logo on `RYPE.toml` too, or if your
theme overrides the icons, run **Preferences: File Icon Theme** and select
**RYPE**. This minimal theme keeps the manifest in TOML language mode.

## Error checking

In a trusted workspace, RYPE checks the project on open, after a 350 ms
pause in typing and on save. Hover over a red underline for the compiler
message, press **F8** to jump to it or open **Problems** with **Ctrl+Shift+M**.
The compiler reports the first error in each project. Fix it to see the next.

Set `rype.diagnostics` to `onType` (default), `onSave` or `off`.
**RYPE: Check Project** runs immediately in any mode. Live and manual
checks include unsaved changes to existing source files and manifests
in the project and local dependencies in the same workspace folder.
They never save edits or build an executable. Save new files under `src/`
once so the compiler can discover them. For libraries without `main`,
set `Kind = "library"` in the manifest's `[RYPE]` table.

The VSIX includes a Windows x64 checker. To use a different build, set
`rype.compilerPath` to its absolute executable path. Live checking requires
`rype check --stdin`. Restricted Mode disables compiler execution.

## Navigation

Press **F12** on the name in `Func("Math.ProcessEquation", ...)` to jump to
the method. Hover over a declaration or use **Outline** to find classes,
structs, enums, variants, fields, constants, functions and variables.

Type `Op::` to list an enum's variants, or `program.code[0].` to list fields
on an array element. Match bindings appear only inside their own arm.
Use `typed`, `enum`, `match`, `result`, `matchResult`, `scope`, `break` and
`continue` for snippets. The `extern` snippet declares a C import. The
editor checks its syntax without loading the library.

Type `using`, `main`, `class`, `struct`, `func`, `native`, `var`, `const`, `array`,
`ref`, `mut`, `call`, `if`, `while`, `char1` or `after` for snippets.
The editor recognizes references, fixed arrays, signed and unsigned integer
widths, floats, booleans, hex and binary literals, and bitwise operators.
For example, type `p.` to complete a field or press **F12** on `x` in
`p.x` to find its definition.

```ryp
struct Point( {
    var i32 x, y;
})

publ func main( {
    var Point p = Point { x: 0x20, y: 0b1010 };
    return p.x + p.y;
})
```

Inside the first quoted argument of `Func`, press **Ctrl+Space** to complete
built-ins such as `alloc`, `resize`, `fill`, `copy`, `sizeof`, `free`,
`readBytes` and `writeBytes`. Hover over a call name to see the argument order.
Use the `alloc` or `readBytes` snippet to include a success check and cleanup.
The `parseDigits` snippet inserts a call with a byte offset and digit count.

## Imports

In a trusted workspace, type `using ` at the top of the file and press **Ctrl+Space**
to see module names. Press **F12** on a module to open its source.

```ryp
using RYPE.Math::true;
```

This enables direct calls into `Math.ryp` and retains that file during
`--exclude Unused`. Use `::false` to hide its symbols in the current file.
Each caller needs its own import.

The prefix comes from `Namespace` in the manifest's `[RYPE]` table. Otherwise
the compiler derives it from `Project`, so `Test Program` becomes `TestProgram`.
For `src/utils/Math.ryp`, use `TestProgram.utils.Math` or `TestProgram.Math`
when the basename is unique. Names are case-sensitive.

The indexer honors `Exclude` and searches direct local dependencies listed in
`[dependencies]` when both projects are in the same trusted workspace folder.
Import a dependency with its own namespace. The indexer skips network paths,
linked dependency directories and transitive dependencies. Local names remain
available in restricted mode. Incomplete programs can confuse the scanner.

### Restored packages

Add a direct package dependency to `RYPE.toml`, using an exact version on
GitHub Packages or a relative path such as `"../MyProject2-1.0.0.rypp"`.

```toml
[dependencies]
MyProject2 = "ghcr:owner/myproject2@1.0.0"
```

Save the manifest. In the project terminal, pass the exact quoted value to
`rype use` to restore that package and its dependencies.

```powershell
rype use "ghcr:owner/myproject2@1.0.0"
```

Replace the example with your actual package source. Use `rype fetch` to
restore every dependency. The editor never downloads packages.

Type `using ` to see the restored modules. If the package contains
`src/Externals.ryp` with namespace `MyProject2`, enable it in each caller.

```ryp
using MyProject2.Externals::true;
```

Inside `Func("`, completion offers functions and qualified methods such as
`Counter.Step`. Type `var ` for types, `point.` for fields or `Op::` for enum
variants. Hover to inspect a signature or press **F12** to open its source.
`::false` keeps that module's symbols out of suggestions.

The extension refreshes after a restore. It checks the source recorded in
`RYPE.lock` and `target/packages/MyProject2/.rype-source` against the
manifest before showing the package. If they disagree, run `rype use` again.

### Gamepad and OpenXR

The VSIX includes the module sources for navigation and error checking.
Add either or both entries to your project's `RYPE.toml`.

```toml
[dependencies]
Gamepad = "rype:gamepad"
VR = "rype:vr"
```

Import each enabled module where you use it.

```ryp
using RYPE.gamepad.controller::true;
using RYPE.vr.openxr::true;
```

Press **F12** on `Gamepad.Button` or `XrPosition` to inspect the source.
Running the program requires SDL3 for gamepads or an OpenXR host for VR.

## Development

After building RYPE, run these commands from the repository root in PowerShell.
Packaging uses Node.js 22.2 or later and requires no npm dependencies.

```powershell
node editor/vscode/pack.js
.\editor\vscode\test.ps1
```

The PowerShell checks verify the VSIX contents and exercise the compiler on
saved and unsaved sources, including a local package restored with `rype use`.
Build the package helper alongside the CLI before testing. Set
`RYPE_TEST_COMPILER` to test another compiler.
