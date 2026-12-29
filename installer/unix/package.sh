#!/bin/sh
# Run from this checkout after rebuilding the self-hosted Windows compiler.
set -eu
export COPYFILE_DISABLE=1 LC_ALL=C
cd "$(dirname "$0")/../.."
[ -s target/release/rype.c ] || { echo "Build target/release/rype.c first." >&2; exit 1; }
tools=target/package-tools
for arch in linux-amd64 linux-arm64 darwin-amd64 darwin-arm64; do
    [ -s "$tools/$arch/rype-package" ] || {
        echo "Missing $arch package tool. Run installer/build-packages.ps1 first." >&2
        exit 1
    }
done
out="$PWD/target/installers"
mkdir -p "$out"
work=$(mktemp -d "${TMPDIR:-/tmp}/rype-pack.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
base="$work/base"
dest="$base/payload"
mkdir -p "$dest/bootstrap" "$dest/src" "$dest/docs" "$dest/examples/Gamepad/src"
cp bootstrap/BootStrap.c installer/unix/posix-driver.h installer/unix/posix-project.h "$dest/bootstrap/"
mkdir -p "$dest/src/vr" "$dest/src/gamepad"
cp src/gamepad/controller.ryp src/gamepad/discover.h "$dest/src/gamepad/"
cp src/vr/actions.h src/vr/openxr.ryp src/vr/rype_openxr.h "$dest/src/vr/"
cp LICENSE "$dest/"
cp docs/GAMEPAD.md docs/VR.md docs/PACKAGES.md "$tools/GO-LICENSE.txt" "$dest/docs/"
cp Examples/Gamepad/RYPE.toml "$dest/examples/Gamepad/"
cp Examples/Gamepad/src/main.ryp "$dest/examples/Gamepad/src/"
cp target/release/rype.c "$base/"
sed -n 's/^Version = "\([0-9.]*\)".*/\1/p' RYPE.toml > "$base/version"
cp installer/unix/README.md "$base/"
for os in linux macos; do
    folder="RYPE-Setup-$os"
    dir="$work/$folder"
    cp -R "$base" "$dir"
    case $os in
        linux) echo Linux > "$dir/system"; name=install.sh; host=linux ;;
        macos) echo Darwin > "$dir/system"; name=Install.command; host=darwin ;;
    esac
    for cpu in amd64 arm64; do
        cp "$tools/$host-$cpu/rype-package" "$dir/rype-package-$cpu"
    done
    tr -d '\r' < installer/unix/setup.sh > "$dir/$name"
    find "$dir" -type f -exec chmod 644 {} +
    chmod 755 "$dir/$name"
    # Never ship the builder's workstation user or group names.
    if tar --version | grep -q 'GNU tar'; then
        tar --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner \
            -czf "$out/$folder.tar.gz" -C "$work" "$folder"
    else
        tar --uid 0 --gid 0 --uname root --gname root \
            -czf "$out/$folder.tar.gz" -C "$work" "$folder"
    fi
    echo "$out/$folder.tar.gz"
done
