# Syllabender

**Make your guitar sing in syllables.**

Syllabender is a free, open-source macOS audio effect that turns clean monophonic guitar into a bright, stylized singing voice. Your notes, bends, vibrato, dynamics, and pick attacks drive the original recorded **Bright Singer**, the optional procedural **Retro Robot**, or an installed sample voice pack in real time.

![Syllabender standalone interface](docs/media/syllabender-ui.png)

[![CI](https://github.com/AnikIslam7/syllabender/actions/workflows/ci.yml/badge.svg)](https://github.com/AnikIslam7/syllabender/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

## What it does

- Tracks standard-guitar notes from E2 through E6 without MIDI or a special pickup.
- Keeps bends and vibrato fluid while advancing syllables only on a new pick attack.
- Offers Ahh, Lah, Nya, deterministic Scat/Random, and custom Phrase modes.
- Runs as an Audio Unit in Logic Pro, a VST3 in compatible hosts, or a standalone CoreAudio app.
- Ships as a Universal Binary for Apple Silicon and Intel on macOS 13+.
- Loads safely validated, legally sourced `.syllabenderpack` voice packs.
- Bundles a 13-token recorded singer performed by AnikIslam7 and released under MIT.

The result is intentionally characterful rather than natural speech synthesis: a cleaned and formant-shaped recorded voice, played like a compact guitar effect.

## Quick start in Logic Pro

1. Connect a guitar through an audio interface and create a mono audio track.
2. Insert **Audio FX → AnikIslam7 → Syllabender**.
3. Use a clean, single-note input. Start with the **Nya Lead** preset.
4. Set Logic's I/O buffer to 64 samples, enable input monitoring, and keep Low Latency Mode available for larger sessions.
5. Start with **Gate** at its –38 dB default. Raise it until muted strings are quiet, then raise **Track** only as needed.

`Bend` follows continuous pitch; `Snap` quantizes to the nearest semitone. The active effect is voice-only until **Direct** is raised. Host bypass always returns the original input.

## Phrase mode

Enter tokens separated by spaces or commas. Input is case-insensitive and limited to 256 playable tokens:

```text
ah eh ee oh oo la li loo na nya ma pa ya
```

Unsupported tokens are reported and excluded. Repeated picks of the same note advance the phrase; a bend without a new attack does not. **Restart on Play** resets the deterministic sequence when transport starts.

## Install an unsigned release

Release builds are locally ad-hoc signed but are not Apple Developer-ID notarized. Download a release, read its included `INSTALLATION.md`, and run:

```bash
./install-macos.sh
```

The transparent installer explains the Gatekeeper tradeoff before doing anything, uses no administrator access, and writes only to `~/Applications` and the user plug-in folders. See [the full installation and manual steps](docs/INSTALLATION.md).

## Build from source

Requirements: macOS 13+, Xcode command-line tools, Git, CMake 3.25+, and approximately 1 GB for dependencies/builds.

```bash
./scripts/bootstrap-deps.sh
cmake --preset core-debug
cmake --build --preset core-debug --parallel
ctest --preset core-debug

cmake --preset macos-universal
cmake --build --preset macos-universal --parallel
```

Outputs are placed in `build/macos-universal/out/`. Dependency revisions are pinned in [`dependencies.lock`](dependencies.lock); the small offline voice-renderer headers are vendored with their licenses, while the larger plug-in SDK dependencies are downloaded during bootstrap. Build details are in [docs/BUILDING.md](docs/BUILDING.md).

## Voice packs

**Bright Singer** is the default recorded voice. AnikIslam7 performed and MIT-licensed its original syllables; the published assets are gently denoised, formant-shaped, warmed, level-matched, and rendered into seven hidden E2–E6 pitch zones. The UI still presents one cohesive voice, while the engine blends neighboring zones to avoid extreme real-time transposition or abrupt timbre boundaries. **Paper Robot** remains the deterministic procedural reference pack. Validate either with:

```bash
build/core-debug/syllabender_pack_tool validate path/to/Voice.syllabenderpack
```

See [the voice-pack authoring guide](docs/VOICE_PACKS.md) for the manifest schema, WAV requirements, looping advice, licensing, and security rules.

## Architecture and quality

The C++17 engine uses a 12 kHz analysis path, a causal 288-sample YIN-style tracker, onset-driven sequencing, harmonic-jump rejection, crossfaded sample zones, and an allocation-free render loop. Pack parsing, WAV decoding, and file operations happen outside the audio callback. Read [the architecture](docs/ARCHITECTURE.md) and [validation guide](docs/TESTING.md).

## Inspiration and intellectual property

Syllabender is historically inspired by the broad idea of guitar-controlled vocal effects, including Korg's discontinued Miku Stomp. It is an independent implementation with an original product name, interface, abstract mascot, synthesis code, and voice assets. This repository contains no Hatsune Miku or Korg artwork, branding, extracted audio, reverse-engineered firmware, or proprietary voice library. Those names belong to their respective owners and are used only for factual historical context.

## Project links

- [Architecture](docs/ARCHITECTURE.md)
- [Build guide](docs/BUILDING.md)
- [Installation](docs/INSTALLATION.md)
- [Testing](docs/TESTING.md)
- [Performance results](docs/PERFORMANCE.md)
- [Voice-pack guide](docs/VOICE_PACKS.md)
- [Roadmap](docs/ROADMAP.md)
- [Third-party notices](THIRD_PARTY_NOTICES.md)
- [Contributing](CONTRIBUTING.md)

Syllabender's original code and bundled assets are available under the [MIT License](LICENSE). Dependency licenses remain in force.
