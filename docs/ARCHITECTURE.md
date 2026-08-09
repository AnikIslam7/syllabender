# Architecture

```mermaid
flowchart LR
  I["Mono/stereo guitar input"] --> M["Mono analysis sum"]
  I --> D["Zero-latency Direct path"]
  M --> E["Envelope + onset detector"]
  M --> DS["Low-pass + 12 kHz downsample"]
  DS --> Y["512-sample YIN-style tracker"]
  Y --> C["Confidence + pitch state"]
  E --> Q["Onset-gated syllable sequencer"]
  C --> Q
  Q --> P["Procedural formant voice"]
  Q --> S["Pitch-synchronous sample voice"]
  P --> V["Voice envelope + level"]
  S --> V
  D --> O["Mix + output gain"]
  V --> O
```

## Real-time boundary

`SyllabenderEngine::process()` is the render boundary. Its reachable DSP code uses preallocated fixed-size arrays, immutable preloaded samples, atomics for UI snapshots, and scalar state. It performs no heap allocation, file access, logging, locks, or UI calls.

The UI/host side parses phrase text into double-buffered fixed token arrays. Voice-pack manifests and WAV files are validated and decoded before an immutable pack pointer is offered to the audio thread. Pack owners remain alive for the plug-in instance, so pointer swaps never perform reference counting or destruction in the callback.

## Tracking

The analysis path low-passes the input and downsamples it to 12 kHz. A 512-sample causal window gives approximately 42.7 ms of pitch history, with a 32-sample analysis hop. The tracker computes the YIN cumulative mean normalized difference, chooses a threshold minimum, and applies parabolic lag interpolation. Confidence and the E2–E6 range gate new notes. An active voice holds its last reliable pitch through dropouts up to 300 ms, then enters the configured release instead of cutting abruptly or producing a random note.

The onset detector uses fast/slow envelope followers, a configurable input gate, ratio threshold, hysteresis, and a 50 ms refractory interval. Onsets advance the sequencer. Pitch updates alone retune the active token, which preserves legato movement, vibrato, and bends.

## Voices

The procedural engine combines a PolyBLEP band-limited glottal source, three resonators, deterministic noise, and token-specific consonant/nasal/plosive gestures. Formant shift moves resonances independently of guitar pitch.

Sample packs play an optional transposed attack followed by a pitch-synchronous overlap/add sustain. Positive-going cycle marks are prepared while the pack loads, outside the render callback; overlapping grains then change the sung fundamental while preserving the recorded vocal-tract shape. A 45 ms transition blends the attack into the sustain. Guitar pitch maps one-to-one across E2–E6, so an ascending performance cannot wrap down an octave at a singer-register boundary. Pack samples are mono and immutable after loading.

Bright Singer is preprocessed offline from an original MIT-licensed performance. The deterministic preparation step profiles leading room noise, applies conservative spectral reduction and rumble removal, gently corrects each token to C3, applies the selected youthful formant profile, adds broad warmth/upper-mid smoothing, matches vowel RMS, and exports separate attack/sustain assets. Keeping the source near its recorded pitch avoids the phasey damage of an offline octave shift. The procedural voice remains available as Retro Robot.

## State

Host-automatable parameter indices are append-only and defined in `EParams`. The custom state chunk stores a schema version, phrase, selected pack ID/version, deterministic random seed, restart behavior, and all parameter values. A missing saved pack leaves its identity in state, falls back to Bright Singer, and displays a warning.
