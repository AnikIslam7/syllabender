# Voice-pack authoring

A Syllabender voice pack is a directory whose name ends in `.syllabenderpack`. It contains a UTF-8 `manifest.json` and relative mono WAV assets. Authors are responsible for having the right to distribute every included sound and must state the pack's license.

## Audio preparation

- Mono RIFF/WAVE, 16/24/32-bit integer PCM or 32-bit float.
- 44.1 or 48 kHz.
- Record/render each token at a stable declared MIDI root note.
- Keep the sustain loop inside the file bounds with `loop_start < loop_end`.
- Put noisy consonant attacks before the stable loop region.
- Keep the complete unpacked bundle below 128 MB.

Playback uses a short transposed attack, a 45 ms attack-to-sustain blend, and pitch-synchronous overlap/add for the looped sustain. Syllabender derives cycle marks when the pack loads. A clean, stable, accurately declared root pitch still gives the best result.

## Manifest schema version 1

```json
{
  "schema_version": 1,
  "id": "com.example.paper-voice",
  "name": "Paper Voice",
  "version": "1.0.0",
  "author": "Your Name",
  "license": "CC0-1.0",
  "tokens": {
    "ah": {
      "attack": "samples/ah-attack.wav",
      "sustain": "samples/ah-sustain.wav",
      "root_note": 60,
      "loop_start": 12000,
      "loop_end": 42000,
      "gain_db": -3.0
    }
  },
  "groups": {
    "scat": ["ah"],
    "random": ["ah"]
  }
}
```

Required top-level fields are `schema_version`, `id`, `name`, `version`, `author`, `license`, and a non-empty `tokens` object. `id` must be a stable reverse-DNS identifier. Do not reuse another installed pack's ID.

Each token requires `sustain`, `root_note`, `loop_start`, and `loop_end`. `attack` and `gain_db` are optional. Supported token keys are:

```text
ah eh ee oh oo la li loo na nya ma pa ya
```

`groups.scat` and `groups.random` are optional. If omitted, the built-in group choices are used.

## Validate

```bash
cmake --preset core-debug
cmake --build --preset core-debug --parallel
build/core-debug/syllabender_pack_tool validate MyVoice.syllabenderpack
```

Validation is atomic. Syllabender rejects malformed JSON, duplicate JSON keys, unknown tokens, missing assets, absolute/traversal paths, symlinks, invalid encodings, stereo files, bad sample rates, invalid loop bounds, excessive size, and duplicate installed pack IDs before it activates anything.

## Included packs

`examples/PaperRobot.syllabenderpack` is a complete MIT-licensed reference. Its samples are deterministic renders of Syllabender's own procedural engine. Recreate them with:

```bash
build/core-debug/syllabender_pack_tool render-example examples/PaperRobot.syllabenderpack
```

`examples/BrightSinger.syllabenderpack` is the default recorded character voice. Its processed assets are MIT licensed by the source performer, AnikIslam7. Raw performances remain private and are excluded by `.gitignore`; maintainers can reproducibly prepare authorized local source WAVs with `tools/prepare_recorded_voice.py` and NumPy. The preparation pass applies conservative denoising, gentle pitch correction, youthful formant shaping, warm EQ, and soft compression. At playback, Syllabender uses pitch-synchronous overlap/add for sustains so guitar pitch changes do not drag the singer's formants up and down like an ordinary sampler.

Never package extracted commercial samples, character voices, model weights, or other assets without a license that explicitly allows redistribution.
