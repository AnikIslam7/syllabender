# Building

## Requirements

- macOS 13 or newer
- Xcode and command-line tools
- CMake 3.25 or newer
- Git, curl, unzip, and approximately 1 GB free disk space

No paid Apple Developer account is needed for local builds or ad-hoc-signed GitHub artifacts.

## Dependencies

Run `./scripts/bootstrap-deps.sh`. It checks out iPlug2 and the Steinberg VST3 SDK at the exact commits in `dependencies.lock`, verifies the SHA-256 of iPlug2's prebuilt macOS graphics archive, and applies the small documented standalone-default patch. Those large dependencies are ignored by Git. The compact Signalsmith headers used only by the offline voice-zone renderer are vendored with their license texts.

## Fast DSP build

```bash
cmake --preset core-debug
cmake --build --preset core-debug --parallel
ctest --preset core-debug
```

## Universal release build

```bash
cmake --preset macos-universal
cmake --build --preset macos-universal --parallel
ctest --test-dir build/macos-universal --output-on-failure
```

Confirm both slices:

```bash
lipo -info build/macos-universal/out/Syllabender.app/Contents/MacOS/Syllabender
lipo -info build/macos-universal/out/Syllabender.component/Contents/MacOS/Syllabender
lipo -info build/macos-universal/out/Syllabender.vst3/Contents/MacOS/Syllabender
```

## Regenerate a recorded voice pack

The voice preparation script cleans and levels source recordings, then invokes the offline Signalsmith renderer to create the hidden pitch zones:

```bash
cmake --build --preset core-debug --target syllabender_voice_zone_tool --parallel
python3 tools/prepare_recorded_voice.py path/to/source-wavs path/to/Voice.syllabenderpack \
  --zone-tool build/core-debug/syllabender_voice_zone_tool
```

The renderer is a build-time authoring tool only; it is not linked into the AU, VST3, or standalone app.

## Package

```bash
./scripts/package-release.sh 1.0.0
```

This copies the three bundles, applies local ad-hoc signatures, includes the user-level installer and documentation, generates per-file and archive checksums, and creates `dist/Syllabender-1.0.0-macOS.zip`.
