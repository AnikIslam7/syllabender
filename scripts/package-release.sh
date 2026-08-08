#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
VERSION="${1:-1.0.0}"
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+([+-][A-Za-z0-9.-]+)?$ ]] || { echo "Invalid semantic version: $VERSION" >&2; exit 1; }
BUILD_DIR="$PROJECT_DIR/build/macos-universal/out"
DIST_ROOT="$PROJECT_DIR/dist"
PACKAGE_DIR="$DIST_ROOT/Syllabender-$VERSION-macOS"

for bundle in Syllabender.app Syllabender.component Syllabender.vst3; do
  [[ -d "$BUILD_DIR/$bundle" ]] || { echo "Build artifact missing: $BUILD_DIR/$bundle" >&2; exit 1; }
done

rm -rf "$PACKAGE_DIR"
mkdir -p "$PACKAGE_DIR/artifacts"
for bundle in Syllabender.app Syllabender.component Syllabender.vst3; do
  /bin/cp -R -X "$BUILD_DIR/$bundle" "$PACKAGE_DIR/artifacts/$bundle"
  xattr -cr "$PACKAGE_DIR/artifacts/$bundle"
  xattr -d com.apple.FinderInfo "$PACKAGE_DIR/artifacts/$bundle" 2>/dev/null || true
  xattr -d com.apple.ResourceFork "$PACKAGE_DIR/artifacts/$bundle" 2>/dev/null || true
  codesign --force --deep --sign - "$PACKAGE_DIR/artifacts/$bundle"
  codesign --verify --deep --strict "$PACKAGE_DIR/artifacts/$bundle"
done
mkdir -p "$PACKAGE_DIR/VoicePacks"
/bin/cp -R -X "$PROJECT_DIR/examples/PaperRobot.syllabenderpack" "$PACKAGE_DIR/VoicePacks/PaperRobot.syllabenderpack"
cp "$PROJECT_DIR/scripts/install-macos.sh" "$PACKAGE_DIR/install-macos.sh"
cp "$PROJECT_DIR/docs/INSTALLATION.md" "$PACKAGE_DIR/INSTALLATION.md"
cp "$PROJECT_DIR/LICENSE" "$PACKAGE_DIR/LICENSE"
cp "$PROJECT_DIR/THIRD_PARTY_NOTICES.md" "$PACKAGE_DIR/THIRD_PARTY_NOTICES.md"
cp "$PROJECT_DIR/resources/fonts/LICENSE.txt" "$PACKAGE_DIR/ROBOTO-LICENSE.txt"
chmod +x "$PACKAGE_DIR/install-macos.sh"

(
  cd "$PACKAGE_DIR"
  find artifacts VoicePacks -type f | LC_ALL=C sort | while IFS= read -r file; do shasum -a 256 "$file"; done > SHA256SUMS
)

mkdir -p "$DIST_ROOT"
ditto -c -k --norsrc --noextattr --keepParent "$PACKAGE_DIR" "$DIST_ROOT/Syllabender-$VERSION-macOS.zip"
shasum -a 256 "$DIST_ROOT/Syllabender-$VERSION-macOS.zip" > "$DIST_ROOT/Syllabender-$VERSION-macOS.zip.sha256"
echo "Created $DIST_ROOT/Syllabender-$VERSION-macOS.zip"
