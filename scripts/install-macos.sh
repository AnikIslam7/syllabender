#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ARTIFACT_DIR="$SCRIPT_DIR/artifacts"
if [[ ! -d "$ARTIFACT_DIR" ]]; then
  ARTIFACT_DIR="${SYLLABENDER_ARTIFACT_DIR:-$SCRIPT_DIR/../build/macos-universal/out}"
fi

YES=0
if [[ "${1:-}" == "--yes" ]]; then YES=1; fi

APP_SOURCE="$ARTIFACT_DIR/Syllabender.app"
AU_SOURCE="$ARTIFACT_DIR/Syllabender.component"
VST3_SOURCE="$ARTIFACT_DIR/Syllabender.vst3"
for item in "$APP_SOURCE" "$AU_SOURCE" "$VST3_SOURCE"; do
  [[ -d "$item" ]] || { echo "Missing release artifact: $item" >&2; exit 1; }
done

echo "Syllabender is distributed without Apple Developer-ID notarization."
echo "This installer copies only into your user account, removes quarantine only"
echo "from these Syllabender bundles, and applies local ad-hoc signatures."
echo "No administrator password is needed. Gatekeeper cannot verify the publisher."
if [[ "$YES" -ne 1 ]]; then
  read -r -p "Continue? [y/N] " reply
  [[ "$reply" == "y" || "$reply" == "Y" ]] || exit 0
fi

INSTALL_BASE="${SYLLABENDER_INSTALL_ROOT:-$HOME}"
APP_DEST_DIR="$INSTALL_BASE/Applications"
AU_DEST_DIR="$INSTALL_BASE/Library/Audio/Plug-Ins/Components"
VST3_DEST_DIR="$INSTALL_BASE/Library/Audio/Plug-Ins/VST3"
mkdir -p "$APP_DEST_DIR" "$AU_DEST_DIR" "$VST3_DEST_DIR"

install_bundle() {
  local source="$1"
  local destination_dir="$2"
  local destination="$destination_dir/$(basename "$source")"
  if [[ -e "$destination" ]]; then
    timestamp="$(date +%Y%m%d-%H%M%S)"
    mv "$destination" "$destination.backup-$timestamp"
    echo "Backed up the existing bundle to $destination.backup-$timestamp"
  fi
  /bin/cp -R -X "$source" "$destination"
  xattr -dr com.apple.quarantine "$destination" 2>/dev/null || true
  xattr -d com.apple.FinderInfo "$destination" 2>/dev/null || true
  xattr -d com.apple.ResourceFork "$destination" 2>/dev/null || true
  codesign --force --deep --sign - "$destination"
  codesign --verify --deep --strict "$destination"
  echo "Installed $destination"
}

install_bundle "$APP_SOURCE" "$APP_DEST_DIR"
install_bundle "$AU_SOURCE" "$AU_DEST_DIR"
install_bundle "$VST3_SOURCE" "$VST3_DEST_DIR"

if [[ -z "${SYLLABENDER_INSTALL_ROOT:-}" ]]; then
  killall -9 AudioComponentRegistrar 2>/dev/null || true
fi
echo "Installation complete. Restart Logic Pro, then insert Audio FX > AnikIslam7 > Syllabender."
