#!/bin/bash
# ImpulseRack Lite (IR loader only) installer for macOS.
# Downloads the test build, installs the VST3 + AU into your user plugin folders,
# and clears the macOS quarantine flag so DAWs can load them.
set -euo pipefail

VERSION="v0.11.0-test"
ZIP_NAME="ImpulseRackLite-macOS-v0.11.0.zip"
URL="https://github.com/giholm/ImpulseRack/releases/download/${VERSION}/${ZIP_NAME}"
SHA256="35f1c9b755a8d09d5d0be891373af5f26c0a69475812af807cd22bc8f3c9badd"

VST3_DIR="$HOME/Library/Audio/Plug-Ins/VST3"
AU_DIR="$HOME/Library/Audio/Plug-Ins/Components"
# Only older "ImpulseRack Lite" bundles are removed; the full ImpulseRack is never touched.
KNOWN_NAMES="ImpulseRack Lite"

say() { printf '\n==> %s\n' "$1"; }
fail() { printf '\nERROR: %s\n' "$1" >&2; exit 1; }

[ "$(uname)" = "Darwin" ] || fail "This installer only runs on macOS."
[ "$SHA256" != "PLACEHOLDER" ] || fail "This Lite release has not been published yet (checksum not filled in)."

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

say "Downloading ImpulseRack Lite ${VERSION}"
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
n="$KNOWN_NAMES"; for _ in once; do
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
n="$KNOWN_NAMES"; for _ in once; do
  for extra in "/Library/Audio/Plug-Ins/VST3/$n.vst3" "/Library/Audio/Plug-Ins/Components/$n.component"; do
    if [ -e "$extra" ]; then
      printf '\nNOTE: Another copy also exists at %s\n      Remove it with:  sudo rm -rf "%s"\n' "$extra" "$extra"
    fi
  done
done

printf '\nDone! Installed:\n'
printf '  %s\n' "${INSTALLED[@]}"
printf '\nNow quit and reopen your DAW and rescan plug-ins. Look for MyStudio > ImpulseRack Lite.\n'
