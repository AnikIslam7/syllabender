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

## Resynthesize a stable phoneme with WORLD

The optional WORLD authoring pass separates a legally sourced vocal recording's pitch from its timbre and breath components, then renders a continuous sustain at an exact MIDI note. It does not repeat a short waveform segment and is never linked into the plug-in:

```bash
python3 -m venv .tools/voice-venv
.tools/voice-venv/bin/pip install -r tools/requirements-voice.txt
.tools/voice-venv/bin/python tools/world_resynthesize_voice.py \
  path/to/ah.wav path/to/ah-m64.wav --midi 64 --duration 3 --spectral-motion 0.08
```

The input must be a clean mono PCM WAV sampled at 16 kHz or higher. `--spectral-motion 0` freezes the median vocal envelope; higher values retain progressively more of the source's natural timbral evolution. Only use source performances and generated voices whose licenses explicitly allow the intended output distribution.

To generate a complete consonant-aware, seven-zone evaluation bank, provide
all 13 token WAVs and run:

```bash
.tools/voice-venv/bin/python tools/prepare_world_voice.py \
  path/to/source-wavs voice_sources/private/BrightSinger.syllabenderpack \
  --spectral-motion 0.08 --formant-follow 0.65
```

The batch renderer preserves each consonant attack, stabilizes the vowel, and
renders exact roots from E2 through E6. Gradual formant following keeps extreme
registers full without changing the approved E4 vocal envelope. Private or
license-pending banks should remain under the ignored `voice_sources/`
directory. They can be embedded in a local build without replacing the
publishable example assets:

```bash
cmake --preset macos-universal \
  -DSYLLABENDER_BRIGHT_SINGER_DIR="$PWD/voice_sources/private/BrightSinger.syllabenderpack"
cmake --build --preset macos-universal --parallel
```

## Package

```bash
./scripts/package-release.sh 1.0.0
```

This copies the three bundles, applies local ad-hoc signatures, includes the user-level installer and documentation, generates per-file and archive checksums, and creates `dist/Syllabender-1.0.0-macOS.zip`.
