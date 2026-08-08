#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
THIRD_PARTY_DIR="$PROJECT_DIR/third_party"
IPLUG_DIR="$THIRD_PARTY_DIR/iPlug2"

# shellcheck disable=SC1091
source "$PROJECT_DIR/dependencies.lock"

mkdir -p "$THIRD_PARTY_DIR"
if [[ ! -d "$IPLUG_DIR/.git" ]]; then
  git clone "$IPLUG2_URL" "$IPLUG_DIR"
  git -C "$IPLUG_DIR" checkout "$IPLUG2_COMMIT"
elif [[ "$(git -C "$IPLUG_DIR" rev-parse HEAD)" != "$IPLUG2_COMMIT" ]]; then
  echo "third_party/iPlug2 exists at a different revision; move it aside and rerun." >&2
  exit 1
fi

PATCH_FILE="$PROJECT_DIR/patches/iplug2-standalone-defaults.patch"
if git -C "$IPLUG_DIR" apply --check "$PATCH_FILE" 2>/dev/null; then
  git -C "$IPLUG_DIR" apply "$PATCH_FILE"
elif ! git -C "$IPLUG_DIR" apply --reverse --check "$PATCH_FILE" 2>/dev/null; then
  echo "The required standalone-defaults patch does not match the pinned iPlug2 checkout." >&2
  exit 1
fi

TEMP_DIR="$(mktemp -d "${TMPDIR:-/tmp}/syllabender-deps.XXXXXX")"
trap 'rm -rf "$TEMP_DIR"' EXIT

if [[ ! -f "$IPLUG_DIR/Dependencies/Build/mac/lib/libfreetype.a" ]]; then
  echo "Downloading checksum-pinned iPlug2 macOS graphics libraries..."
  curl --fail --location "$IPLUG2_MAC_DEPS_URL" --output "$TEMP_DIR/IPLUG2_DEPS_MAC.zip"
  echo "$IPLUG2_MAC_DEPS_SHA256  $TEMP_DIR/IPLUG2_DEPS_MAC.zip" | shasum -a 256 --check
  unzip -q "$TEMP_DIR/IPLUG2_DEPS_MAC.zip" -d "$TEMP_DIR/graphics"
  rm -rf "$IPLUG_DIR/Dependencies/Build/mac" "$IPLUG_DIR/Dependencies/Build/src"
  mkdir -p "$IPLUG_DIR/Dependencies/Build"
  mv "$TEMP_DIR/graphics/IPLUG2_DEPS_MAC/mac" "$IPLUG_DIR/Dependencies/Build/mac"
  mv "$TEMP_DIR/graphics/IPLUG2_DEPS_MAC/src" "$IPLUG_DIR/Dependencies/Build/src"
fi

VST3_DIR="$IPLUG_DIR/Dependencies/IPlug/VST3_SDK"
if [[ ! -d "$VST3_DIR/.git" ]] || [[ "$(git -C "$VST3_DIR" rev-parse HEAD 2>/dev/null || true)" != "$VST3_SDK_COMMIT" ]]; then
  echo "Downloading the pinned Steinberg VST3 SDK..."
  git clone --depth 1 "$VST3_SDK_URL" "$TEMP_DIR/VST3_SDK"
  git -C "$TEMP_DIR/VST3_SDK" checkout "$VST3_SDK_COMMIT"
  git -C "$TEMP_DIR/VST3_SDK" submodule update --init --depth 1 base cmake pluginterfaces public.sdk
  rm -rf "$VST3_DIR"
  mv "$TEMP_DIR/VST3_SDK" "$VST3_DIR"
fi

echo "Dependencies are ready at $THIRD_PARTY_DIR"
