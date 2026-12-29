# RYPE packages

A `.rypp` file is a ZIP of a library's source. RYPE reads it directly and builds the imported code for the consuming app's target. Keep your `main` function in the app.

## Make your first package

Run `rype new MyProject2 --lib`. Rename `src/lib.ryp` to `src/Externals.ryp` in that project. Keep the generated `Add` function. Set the version in `MyProject2/RYPE.toml`.

```toml
[RYPE]
Project = "MyProject2"
Version = "1.0.0"
Kind = "library"
```

Run `rype compile MyProject2 --package` or `rype package MyProject2`. Both check the code and print the path to `MyProject2/target/package/MyProject2-1.0.0.rypp`. Ordinary `rype compile` still builds an executable for an app or a native shared library for `Kind = "library"`.

RYPE includes `RYPE.toml`, `src/**/*.ryp` and optional root `README.md` and `LICENSE`. Check these files before sharing. The archive omits build output, the lockfile, nested projects and the direct source folder named by `Exclude`. Names must be portable. Links, binary files, absolute paths, unsafe paths, duplicate names and case collisions are rejected. A package can contain up to 4,096 paths and 32 MiB each of compressed and expanded data.

## Try it locally

Run `rype new App` next to `MyProject2`. Add this to `App/RYPE.toml`.

```toml
[dependencies]
MyProject2 = "../MyProject2/target/package/MyProject2-1.0.0.rypp"
```

Save the manifest. To get completions before building, run this from the folder containing `App` and `MyProject2`.

```sh
rype use "../MyProject2/target/package/MyProject2-1.0.0.rypp" App
```

Replace `App/src/main.ryp` with the following code.

```ryp
using MyProject2.Externals::true;

publ func main( {
    return Func("Add", 20, 22);
})
```

Run `rype run App`. It restores the package and prints `42`. You can also copy the archive into `App/vendor/` and use `MyProject2 = "vendor/MyProject2-1.0.0.rypp"`. Paths are relative to the manifest and use `/`.

## Publish on GitHub Packages

Use the [GitHub Container Registry](https://docs.github.com/en/packages/working-with-a-github-packages-registry/working-with-the-container-registry) to host the ZIP as a single OCI artifact. The publisher needs [ORAS](https://oras.land/docs/commands/oras_push/) and permission to publish to the chosen account. Consumers only need RYPE.

Replace `owner` with your lowercase GitHub user or organization. Sign in to `ghcr.io` using ORAS with a credential permitted to write packages. From `MyProject2/target/package`, run the following command when ready to publish.

```sh
oras push ghcr.io/owner/myproject2:1.0.0 MyProject2-1.0.0.rypp:application/vnd.rype.package.v1+zip
```

Set the GitHub package's visibility to **Public** if it is intended for public use. This version of RYPE only pulls public packages. It never requests your GitHub credentials. The tag must match `Version` exactly. Use numeric versions like `1.0.0`, `0.0.0.0` or `1.0.0-rc.1`. Publish a new version for changed contents.

## Use a public package

In the consuming project, replace the local dependency with the registry address. Use the real owner and repository. The import in `main.ryp` stays the same.

```toml
[dependencies]
MyProject2 = "ghcr:owner/myproject2@1.0.0"
```

The key on the left must match the package's `Namespace`, which defaults to the identifier derived from `Project`. The address on the right uniquely identifies the publisher and version. RYPE never guesses the publisher from a `using` line.

## Restore one dependency for autocomplete

Save `RYPE.toml` and pass the exact value on the right of `=` to `rype use`. Run it anywhere inside the consuming project or add the project directory as the last argument.

```sh
rype use "ghcr:owner/myproject2@1.0.0"
```

This restores `MyProject2` and anything it depends on, preserves other pins and leaves `RYPE.toml` untouched. A typo or an undeclared version fails before any download. RYPE extracts source files to `target/packages/MyProject2/` and records the version, source and checksum in `RYPE.lock`. Local project directories and bundled modules such as `rype:gamepad` are already available without a download.

In a trusted VS Code workspace with the RYPE extension, type `using MyProject2.` to complete the module path. After `using MyProject2.Externals::true;`, type `Func("` to see `Add`. Press **Ctrl+Space** to request suggestions manually. A disabled import (`::false;`) leaves the module's symbols out of completion results. The editor works offline.

## Restore and update all dependencies

- `rype fetch` restores declared packages without building the app. `compile`, `run`, `emit-c` and `package` do this automatically.
- `rype check` and editor diagnostics stay offline. If other packages are still missing, run `rype fetch` to check the entire project.
- The first restore checks the registry digest, package namespace and version. It pins the source and SHA-256 of each archive in `RYPE.lock`. Review and commit this file. Trust the publisher before building and running their source.
- Later builds verify cached bytes and extracted files under `target/packages/`. Keep edits outside that folder. Removing `target/` clears the cache. A fresh restore still has to match the lock.
- To update, change the exact version in `RYPE.toml`, run `rype fetch` and review the lockfile change. If a publisher replaces a pinned release and your cache is empty, RYPE refuses the different bytes.

Packages may import bundled modules like `rype:gamepad` or other exact `ghcr:` packages. A published package cannot depend on local directories or local archives. Each package namespace must resolve to a single source across the graph. RYPE rejects cycles and version conflicts. A project can restore up to 128 packages and 128 MiB of total expanded contents.
