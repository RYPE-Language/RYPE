#!/bin/sh
# Per-user local installation. Never source a startup file from the installer.
set -eu
umask 022
[ "$(id -u)" -ne 0 ] || { echo "Run RYPE Setup as your regular user without sudo." >&2; exit 1; }
case "$HOME" in /|'') echo "A non-root home directory is required." >&2; exit 1;; /*) ;; *) exit 1;; esac
prefix="$HOME/.local/share/rype"
path_line='case ":$PATH:" in *":$HOME/.local/share/rype/bin:"*) ;; *) export PATH="$HOME/.local/share/rype/bin:$PATH" ;; esac # RYPE installer'
marker='.rype-user-install'
self=$(CDPATH= cd -P "$(dirname "$0")" && pwd)
die() { echo "RYPE: $*" >&2; exit 1; }
[ ! -L "$prefix" ] || die "Refusing to modify a symbolic link at $prefix."

update_profile() {
    profile=$1
    mode=$2
    if [ -L "$profile" ] || { [ -e "$profile" ] && [ ! -f "$profile" ]; }; then
        echo "Skipping linked or non-regular file $profile." >&2
        return
    fi
    if [ "$mode" = add ]; then
        if [ ! -e "$profile" ] || ! grep -Fqx "$path_line" "$profile"; then
            if [ -s "$profile" ] && [ -n "$(tail -c 1 "$profile")" ]; then
                printf '\n' >> "$profile"
            fi
            printf '%s\n' "$path_line" >> "$profile"
            echo "Updated $profile"
        fi
    elif [ -f "$profile" ] && grep -Fqx "$path_line" "$profile"; then
        temp=$(mktemp "$profile.rype.XXXXXXXX")
        cp -p "$profile" "$temp"
        awk -v line="$path_line" '$0 != line' "$profile" > "$temp"
        mv "$temp" "$profile"
        echo "Removed the RYPE entry from $profile"
    fi
}

# Only remove the known payload. Preserve any projects or other files the
# user has added under the installation directory.
remove_files() {
    root=$1
    for dir in bin bootstrap src src/gamepad src/vr examples examples/Gamepad examples/Gamepad/src docs; do
        [ ! -L "$root/$dir" ] || die "Unexpected link in $root."
    done
    (
        cd "$root"
        rm -f bin/rype bin/rype-package bootstrap/BootStrap.c bootstrap/posix-driver.h bootstrap/posix-project.h \
            src/gamepad/controller.ryp src/gamepad/discover.h src/vr/openxr.ryp \
            src/vr/actions.h src/vr/rype_openxr.h examples/Gamepad/RYPE.toml \
            examples/Gamepad/src/main.ryp docs/GAMEPAD.md docs/VR.md docs/PACKAGES.md \
            docs/GO-LICENSE.txt LICENSE uninstall.sh "$marker"
        rmdir bin bootstrap src/gamepad src/vr src examples/Gamepad/src examples/Gamepad \
            examples docs 2>/dev/null || :
    )
    rmdir "$root" 2>/dev/null || echo "Retained unrecognized files in $root"
}

if [ "$(basename "$0")" = uninstall.sh ]; then
    [ -f "$prefix/$marker" ] && [ "$self" = "$(cd -P "$prefix" && pwd)" ] || die "Wrong installation path."
    for file in .profile .bash_profile .bash_login .bashrc .zprofile .zshrc; do
        update_profile "$HOME/$file" remove
    done
    remove_files "$prefix"
    echo "RYPE removed. Open a new terminal."
    exit 0
fi

case "$*" in '') path=yes;; --no-path) path=no;; *) die "Usage: $0 [--no-path]";; esac
cd "$self"
[ "$(uname -s)" = "$(cat system)" ] || die "Choose the installer for $(uname -s)."
case "$(uname -m)" in
    x86_64) cpu=amd64 ;;
    arm64|aarch64) cpu=arm64 ;;
    *) die "Expected x86_64 or ARM64.";;
esac
if [ -e "$prefix" ] && [ ! -f "$prefix/$marker" ]; then die "An unrelated folder already exists at $prefix."; fi
cc=${CC:-cc}
command -v "$cc" >/dev/null || die "Install the system C compiler and development headers first."
mkdir -p "$HOME/.local/share"
work=$(mktemp -d "$HOME/.local/share/.rype-build.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM
stage="$work/new"
mkdir -p "$stage/bin"
cp -R payload/. "$stage/"
cp "rype-package-$cpu" "$stage/bin/rype-package"
cp "$self/$(basename "$0")" "$stage/uninstall.sh"
chmod 755 "$stage/uninstall.sh" "$stage/bin/rype-package"
version=$(cat version)
case "$version" in ''|*[!0-9.]*) die "Invalid package version.";; esac
echo "Building RYPE $version for $(uname -s) $(uname -m) with $cc…"
set -- -std=c17 -O2 -D_DEFAULT_SOURCE -D_DARWIN_C_SOURCE -D_XOPEN_SOURCE=700 \
    -DRYPE_COMPILER -DRYPE_POSIX_DRIVER "-DRYPE_VERSION=\"$version\"" \
    -I "$stage/bootstrap" rype.c -o "$stage/bin/rype" -lm
if [ "$(uname -s)" = Linux ]; then set -- "$@" -ldl; fi
"$cc" "$@"
"$stage/bin/rype" new "$work/Smoke" >/dev/null
[ "$("$stage/bin/rype" run "$work/Smoke" --exclude Unused)" = "Hello, RYPE!" ] || die "Compiler smoke test failed."
"$stage/bin/rype" check "$stage/examples/Gamepad"
"$stage/bin/rype" new "$work/Shared" --lib >/dev/null
"$stage/bin/rype" package "$work/Shared" >/dev/null
"$stage/bin/rype" --version > "$stage/$marker"

# Reinstall in place, keeping unrelated files and never following payload links.
if [ -e "$prefix" ]; then
    for dir in bin bootstrap src src/gamepad src/vr examples examples/Gamepad examples/Gamepad/src docs; do
        [ ! -L "$prefix/$dir" ] || die "Unexpected link in $prefix."
    done
    (cd "$stage" && find . -type f -print) | while IFS= read -r file; do
        [ ! -L "$prefix/$file" ] && [ ! -d "$prefix/$file" ] || die "Cannot replace $prefix/$file"
    done
    cp -R "$stage/." "$prefix/"
else
    mv "$stage" "$prefix"
fi
if [ "$path" = yes ]; then
    case "${SHELL:-/bin/sh}" in
        */zsh) update_profile "$HOME/.zprofile" add; update_profile "$HOME/.zshrc" add ;;
        */bash)
            login=.profile
            if [ -f "$HOME/.bash_profile" ]; then login=.bash_profile
            elif [ -f "$HOME/.bash_login" ]; then login=.bash_login; fi
            update_profile "$HOME/$login" add
            update_profile "$HOME/.bashrc" add ;;
        */sh|*/dash) update_profile "$HOME/.profile" add ;;
        *) echo "Add $prefix/bin to PATH in your preferred shell." ;;
    esac
fi
"$prefix/bin/rype" --version
printf 'Installed in %s\nOpen a new terminal or run\n  export PATH="$HOME/.local/share/rype/bin:$PATH"\n' "$prefix"
printf 'To uninstall, run\n  "$HOME/.local/share/rype/uninstall.sh"\n'
