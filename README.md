# Syllabender

**Make your guitar sing in syllables.**

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

## What it is

Syllabender is a free, open-source macOS vocal effect for clean, monophonic electric guitar. It tracks picked notes, bends, slides, vibrato, hammer-ons, and pull-offs, then drives a recorded singing voice in real time—without MIDI or a special pickup.

It includes Ahh, Lah, Nya, Scat, Random, and customizable Phrase modes, with a draggable stomp-box interface and Light/Dark skins. Builds are available as an AUv2 plug-in for Logic Pro, VST3 plug-in, and standalone macOS app.

| Light mode | Dark mode |
| --- | --- |
| ![Syllabender light mode in Logic Pro](docs/media/syllabender-light.png) | ![Syllabender dark mode in Logic Pro](docs/media/syllabender-dark.png) |

## Setup

### Install a release

1. Download and extract the latest macOS release.
2. Run `./install-macos.sh` and read its Gatekeeper notice.
3. Restart Logic Pro.
4. Add **Audio FX → Audio Units → AnikIslam7 → Syllabender** to a mono guitar track.
5. Use a clean input and a 32- or 64-sample I/O buffer for the best response.

The unsigned installer needs no administrator access and writes only to `~/Applications` and `~/Library/Audio/Plug-Ins`. Manual instructions are in [docs/INSTALLATION.md](docs/INSTALLATION.md).

### Build from source

```bash
./scripts/bootstrap-deps.sh
cmake --preset macos-universal
cmake --build --preset macos-universal --parallel
ctest --preset core-debug
```

Build outputs are written to `build/macos-universal/out/`. See [docs/BUILDING.md](docs/BUILDING.md) for the complete build and signing workflow.

## Software dependencies

- macOS 13 or newer
- Xcode command-line tools
- Git
- CMake 3.25 or newer
- iPlug2 and Steinberg VST3 SDK at the revisions in [dependencies.lock](dependencies.lock)
- Signalsmith Stretch/Linear for optional offline voice preparation
- Python 3, NumPy, and PyWORLD only when rebuilding voice assets

The normal plug-in build does not require Python or PyWORLD. Dependency licenses are documented in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Current limitations

- Syllabender expects clean, single-note guitar playing; chords and heavily distorted input are unsupported.
- Very low notes can sound buzzy, rough, or less voice-like.
- Some syllables—especially `nya`—may exhibit audible distortion or resynthesis artifacts.
- Pick noise, fret noise, muted strings, or strong harmonics can occasionally cause a brief, fast pitch shift.
- The first note after silence needs a short pitch-analysis period. Connected notes and subsequent picks respond much faster.
- Voice quality and tracking depend on input level, pickup noise, buffer size, and playing technique.
- Current macOS builds are ad-hoc signed and not Apple-notarized.

## AI authorship

Syllabender is 100% AI-coded. Anik Islam provided the product direction, iterative listening feedback, visual direction, and ElevenLabs-generated seed voices; AI coding agents produced the implementation, DSP, tooling, tests, documentation, and interface code.

The project is an original implementation inspired by the general idea of guitar-controlled vocal effects. It contains no Korg or Hatsune Miku branding, artwork, extracted audio, firmware, or proprietary voice library.

## License

Syllabender's original code and bundled project assets are released under the [MIT License](LICENSE). Third-party components retain their respective licenses.
