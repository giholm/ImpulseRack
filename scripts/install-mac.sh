#!/bin/bash
# ImpulseRack / RackPlugin installer for macOS.
# Downloads the test build, installs the VST3 + AU into your user plugin folders,
# and clears the macOS quarantine flag so DAWs can load them.
set -euo pipefail

VERSION="v0.3.0-test"
ZIP_NAME="ImpulseRack-macOS-v0.3.0.zip"
URL="https://github.com/giholm/ImpulseRack/releases/download/${VERSION}/${ZIP_NAME}"
SHA256="69f9d74cccafff1f84cc2b3e856a475fd68770ed47aa9240f0e888443649f301"

VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"

say() { printf '\n==> %s\n' "$1"; }
fail() { printf '\nERROR: %s\n' "$1" >&2; exit 1; }

[ "$(uname)" = "Darwin" ] || fail "This installer only runs on macOS."

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

say "Downloading ${ZIP_NAME}"
curl -fL --progress-bar -o "$TMP/$ZIP_NAME" "$URL" || fail "Download failed. Check your internet connection."

say "Checking the download"
GOT="$(shasum -a 256 "$TMP/$ZIP_NAME" | awk '{print $1}')"
[ "$GOT" = "$SHA256" ] || fail "Downloaded file is incomplete or changed (checksum mismatch)."

say "Unpacking"
ditto -x -k "$TMP/$ZIP_NAME" "$TMP/unzipped"
[ -d "$TMP/unzipped/dist/RackPlugin.vst3" ] && [ -d "$TMP/unzipped/dist/RackPlugin.component" ] \
  || fail "Unexpected archive contents."

say "Installing into your plug-in folders"
mkdir -p "$VST3_DIR" "$AU_DIR"
rm -rf "$VST3_DIR/RackPlugin.vst3" "$AU_DIR/RackPlugin.component"
ditto "$TMP/unzipped/dist/RackPlugin.vst3"      "$VST3_DIR/RackPlugin.vst3"
ditto "$TMP/unzipped/dist/RackPlugin.component" "$AU_DIR/RackPlugin.component"

say "Clearing the macOS quarantine flag"
xattr -dr com.apple.quarantine "$VST3_DIR/RackPlugin.vst3"      2>/dev/null || true
xattr -dr com.apple.quarantine "$AU_DIR/RackPlugin.component"   2>/dev/null || true

say "Verifying"
codesign --verify "$VST3_DIR/RackPlugin.vst3" && echo "  VST3 signature OK"
codesign --verify "$AU_DIR/RackPlugin.component" && echo "  AU signature OK"
if xattr -lr "$VST3_DIR/RackPlugin.vst3" "$AU_DIR/RackPlugin.component" 2>/dev/null | grep -q quarantine; then
  fail "Quarantine flag is still present. Please send this output to support."
fi
echo "  No quarantine flag"

# Refresh the Audio Unit cache so Logic/GarageBand see the new AU.
killall -9 AudioComponentRegistrar 2>/dev/null || true

# Warn about stray copies that could shadow this install.
for extra in /Library/Audio/Plug-Ins/VST3/RackPlugin.vst3 /Library/Audio/Plug-Ins/Components/RackPlugin.component; do
  if [ -e "$extra" ]; then
    printf '\nNOTE: An older copy also exists at %s\n      Remove it with:  sudo rm -rf "%s"\n' "$extra" "$extra"
  fi
done

printf '\nDone! Installed:\n  %s\n  %s\n\nNow quit and reopen your DAW and rescan plug-ins. Look for MyStudio > RackPlugin.\n' \
  "$VST3_DIR/RackPlugin.vst3" "$AU_DIR/RackPlugin.component"
