#!/bin/sh
# Run both installer and actual binaries under an isolated temporary HOME.
set -eu
cd "$(dirname "$0")/../.."
repo="$PWD"
case "$(uname -s)" in
    Linux) os=linux; install=install.sh ;;
    Darwin) os=macos; install=Install.command ;;
    *) exit 1 ;;
esac
tmp=$(mktemp -d "${TMPDIR:-/tmp}/rype-verify.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
trap 'exit 1' HUP INT TERM
export HOME="$tmp/Test User"
export SHELL=/bin/bash
mkdir -p "$HOME"
cd "$HOME"
printf '%s\n' '# existing profile' > .profile
printf '%s\n' '# existing bashrc' > .bashrc
tar -xzf "$repo/target/installers/RYPE-Setup-$os.tar.gz"
package="RYPE-Setup-$os/$install"
sh "$package"
. "$HOME/.profile"
root="$HOME/.local/share/rype"
[ "$(command -v rype)" = "$root/bin/rype" ]
rype --version
mkdir 'Project Folder'
cd 'Project Folder'
rype new Demo
rype check Demo
[ "$(rype run Demo)" = "Hello, RYPE!" ]
if rype package Demo 2>errors; then exit 1; fi
grep -q 'cannot define main' errors
( cd Demo/src && rype compile --debug --name 'Custom Name' && [ "$(../target/debug/'Custom Name')" = 'Hello, RYPE!' ] )
rype new Shared --lib
shared=$(rype compile Shared --name Shared --exclude Unused)
rype exports "$shared"
[ "$(rype call "$shared" Add 20 22)" = 42 ]
archive=$(rype package Shared)
[ -s "$archive" ]
cp "$archive" 'Local Numbers.rypp'
[ "$(rype compile --package Shared)" = "$archive" ]
cmp 'Local Numbers.rypp' "$archive"
rype new Consumer
printf '\n[dependencies]\nShared = "../Local Numbers.rypp"\n' >> Consumer/RYPE.toml
printf '%s\n' 'using Shared.lib::true; publ func main( { return Func("Add", 20, 22); })' > Consumer/src/main.ryp
if rype check Consumer 2>errors; then exit 1; fi
grep -q 'rype fetch' errors
[ ! -e Consumer/RYPE.lock ]
cp "$archive" 'Local Number.rypp'
if rype use '../Local Number.rypp' Consumer 2>errors; then exit 1; fi
if rype use Shared Consumer 2>errors; then exit 1; fi
if rype use '' Consumer 2>errors; then exit 1; fi
if rype use --lib Consumer 2>errors; then exit 1; fi
if rype use '../Local Numbers.rypp' Consumer extra 2>errors; then exit 1; fi
[ ! -e Consumer/RYPE.lock ]
# Only the selected archive and its own dependencies should be needed.
cp Consumer/RYPE.toml saved.toml
printf 'Missing = "../missing.rypp"\n' >> Consumer/RYPE.toml
( cd Consumer/src && rype use '../Local Numbers.rypp' )
[ ! -e Consumer/target/packages/Missing ]
[ -f Consumer/target/packages/Shared/src/lib.ryp ]
[ -s Consumer/RYPE.lock ]
cp saved.toml Consumer/RYPE.toml
rype check Consumer
rype use '../Local Numbers.rypp' Consumer
rype fetch Consumer
[ -s Consumer/RYPE.lock ]
[ -f Consumer/target/packages/Shared/src/lib.ryp ]
rype check Consumer
[ "$(rype run Consumer --exclude Unused)" = 42 ]
printf 'changed' > Consumer/target/packages/Shared/.rype-source
if rype check Consumer 2>errors; then exit 1; fi
grep -q 'rype fetch' errors
rype new Auto
printf '\n[dependencies]\nShared = "../Local Numbers.rypp"\n' >> Auto/RYPE.toml
cp Consumer/src/main.ryp Auto/src/
[ "$(rype run Auto)" = 42 ]
[ -s Auto/RYPE.lock ]
printf '\n[dependencies]\nNumbers = "../Shared"\n' >> Demo/RYPE.toml
printf '%s\n' 'using Shared.lib::true; publ func main( { return Func("Add", 20, 22); })' > Demo/src/main.ryp
[ "$(rype run Demo --exclude Unused)" = 42 ]
printf '\n[dependencies]\nOther = "../Demo"\n' >> Shared/RYPE.toml
if rype check Demo 2>errors; then exit 1; fi
grep -q 'circular project dependency' errors
cp -R "$root/examples/Gamepad" Controller
rype compile Controller --exclude Unused
mkdir -p VR/src
cp "$repo/Examples/VR/RYPE.toml" VR/
cp "$repo/Examples/VR/src/main.ryp" VR/src/
rype compile VR --name RypeVR
grep -q rype_native_GrabMask VR/target/release/RypeVR.native.h
cd "$HOME"
sh "$package"
[ "$(grep -Fc '# RYPE installer' .bashrc)" = 1 ]
[ "$(grep -Fc '# RYPE installer' .profile)" = 1 ]
touch "$root/keep-me"
"$root/uninstall.sh"
[ -f "$root/keep-me" ]
[ ! -e "$root/bin/rype" ]
[ ! -e "$root/bin/rype-package" ]
[ ! -e "$root/docs/GO-LICENSE.txt" ]
[ "$(cat .profile)" = '# existing profile' ]
[ "$(cat .bashrc)" = '# existing bashrc' ]
echo 'Isolated install, CLI, libraries, packages, device modules, reinstall and uninstall passed.'
