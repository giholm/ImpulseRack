#!/bin/bash
# ImpulseRack installer for macOS.
# Downloads the test build, installs the VST3 + AU into your user plugin folders,
# and clears the macOS quarantine flag so DAWs can load them.
# Name-agnostic: installs whatever *.vst3 / *.component the release zip contains
# (builds up to v0.3.0 were still called RackPlugin).
set -euo pipefail

VERSION="v0.3.0-test"
ZIP_NAME="ImpulseRack-macOS-v0.3.0.zip"
URL="https://github.com/giholm/ImpulseRack/releases/download/${VERSION}/${ZIP_NAME}"
SHA256="69f9d74cccafff1f84cc2b3e856a475fd68770ed47aa9240f0e888443649f301"

VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
# Old (RackPlugin) and new (ImpulseRack) bundle names, removed before installing to avoid duplicates.
KNOWN_NAMES="RackPlugin ImpulseRack"

say() { printf '\n==> %s\n' "$1"; }
fail() { printf '\nERROR: %s\n' "$1" >&2; exit 1; }

[ "$(uname)" = "Darwin" ] || fail "This installer only runs on macOS."

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

say "Downloading ImpulseRack ${VERSION}"
curl -fL --progress-bar -o "$TMP/$ZIP_NAME" "$URL" || fail "Download failed. Check your internet connection."

say "Checking the download"
GOT="$(shasum -a 256 "$TMP/$ZIP_NAME" | awk '{print $1}')"
[ "$GOT" = "$SHA256" ] || fail "Downloaded file is incomplete or changed (checksum mismatch)."

say "Unpacking"
ditto -x -k "$TMP/$ZIP_NAME" "$TMP/unzipped"
shopt -s nullglob
VST3S=("$TMP"/unzipped/dist/*.vst3)
AUS=("$TMP"/unzipped/dist/*.component)
shopt -u nullglob
[ ${#VST3S[@]} -gt 0 ] && [ ${#AUS[@]} -gt 0 ] || fail "Unexpected archive contents (no .vst3 / .component found)."

say "Removing older copies from your plug-in folders"
mkdir -p "$VST3_DIR" "$AU_DIR"
for n in $KNOWN_NAMES; do
  for old in "$VST3_DIR/$n.vst3" "$AU_DIR/$n.component"; do
    if [ -e "$old" ]; then rm -rf "$old"; echo "  removed $old"; fi
  done
done

say "Installing into your plug-in folders"
INSTALLED=()
for src in "${VST3S[@]}"; do dst="$VST3_DIR/$(basename "$src")"; ditto "$src" "$dst"; INSTALLED+=("$dst"); done
for src in "${AUS[@]}";   do dst="$AU_DIR/$(basename "$src")";   ditto "$src" "$dst"; INSTALLED+=("$dst"); done

say "Clearing the macOS quarantine flag"
for p in "${INSTALLED[@]}"; do xattr -dr com.apple.quarantine "$p" 2>/dev/null || true; done

say "Verifying"
for p in "${INSTALLED[@]}"; do
  codesign --verify "$p" && echo "  signature OK: $(basename "$p")"
done
if xattr -lr "${INSTALLED[@]}" 2>/dev/null | grep -q quarantine; then
  fail "Quarantine flag is still present. Please send this output to support."
fi
echo "  No quarantine flag"

# Refresh the Audio Unit cache so Logic/GarageBand see the new AU.
killall -9 AudioComponentRegistrar 2>/dev/null || true

# Warn about system-wide copies that could shadow this install.
for n in $KNOWN_NAMES; do
  for extra in "/Library/Audio/Plug-Ins/VST3/$n.vst3" "/Library/Audio/Plug-Ins/Components/$n.component"; do
    if [ -e "$extra" ]; then
      printf '\nNOTE: Another copy also exists at %s\n      Remove it with:  sudo rm -rf "%s"\n' "$extra" "$extra"
    fi
  done
done

printf '\nDone! Installed:\n'
printf '  %s\n' "${INSTALLED[@]}"
printf '\nNow quit and reopen your DAW and rescan plug-ins. Look for MyStudio > ImpulseRack\n(test builds up to v0.3.0 still show up as MyStudio > RackPlugin).\n'
