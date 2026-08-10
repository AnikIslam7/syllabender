# Architecture

```mermaid
flowchart LR
  I["Mono/stereo guitar input"] --> M["Mono analysis sum"]
  I --> D["Zero-latency Direct path"]
  M --> E["Envelope + onset detector"]
  M --> DS["Low-pass + 12 kHz downsample"]
  DS --> Y["288-sample YIN-style tracker"]
  Y --> C["Confidence + pitch state"]
  E --> Q["Onset-gated syllable sequencer"]
  C --> Q
  Q --> P["Procedural formant voice"]
  Q --> S["Zoned sample voice"]
  P --> V["Voice envelope + level"]
  S --> V
  D --> O["Mix + output gain"]
  V --> O
```

## Real-time boundary

`SyllabenderEngine::process()` is the render boundary. Its reachable DSP code uses preallocated fixed-size arrays, immutable preloaded samples, atomics for UI snapshots, and scalar state. It performs no heap allocation, file access, logging, locks, or UI calls.

The UI/host side parses phrase text into double-buffered fixed token arrays. Voice-pack manifests and WAV files are validated and decoded before an immutable pack pointer is offered to the audio thread. Pack owners remain alive for the plug-in instance, so pointer swaps never perform reference counting or destruction in the callback.

## Tracking

The analysis path low-passes the input and downsamples it to 12 kHz. A 288-sample causal window gives 24 ms of pitch history, with a 24-sample (2 ms) analysis hop. The tracker computes the YIN cumulative mean normalized difference, chooses a threshold minimum, and applies parabolic lag interpolation. Confidence and the E2–E6 range gate new notes.

The onset detector uses fast/slow envelope followers, a configurable input gate, ratio threshold, hysteresis, and a 50 ms refractory interval. A new onset clears the old analysis window and must receive two stable, high-confidence post-onset analyses before it can advance the sequencer. This rejects unpitched pick transients, incidental pickup noise, and contamination from the preceding note. During a sustain, octave-related one-hop errors are folded back to the accepted pitch and large non-harmonic jumps must persist before acceptance; normal vibrato, bends, and legato motion pass immediately.

The strict level gate starts new syllables, but it does not truncate a decaying note: after onset, reliable lower-level pitch updates keep the voice open until the fundamental is no longer detectable. A short confidence timeout then starts the configured release. Attack and Release values are defined as time to settle within 60 dB, so an 80 ms release is effectively silent after about 80 ms instead of treating 80 ms as a multi-second exponential tail.

## Voices

The procedural engine combines a PolyBLEP band-limited glottal source, three resonators, deterministic noise, and token-specific consonant/nasal/plosive gestures. Formant shift moves resonances independently of guitar pitch.

Sample packs play an optional attack followed by a cubic-interpolated sustain loop with 30 ms attack/loop crossfades. A token may provide one sample or up to 16 pitch zones; adjacent roots are smoothly blended at each picked onset and the blend remains stable through bends. Bright Singer uses seven roots spaced eight semitones apart, limiting live transposition while avoiding a hard timbre switch at zone boundaries. Guitar pitch maps one-to-one across E2–E6, so an ascending performance cannot wrap down an octave at a singer-register boundary. Pack samples are mono and immutable after loading.

Bright Singer is preprocessed offline from an original MIT-licensed performance. The deterministic preparation step profiles leading room noise, applies conservative spectral reduction and rumble removal, uses pinned MIT-licensed Signalsmith Stretch/Linear to render formant-compensated E2–E6 zones, adds broad warmth/upper-mid smoothing, matches vowel RMS, and exports separate attack/sustain assets. The offline high-quality render avoids both the phasey original shifter and the buzzy grain renderer. The procedural voice remains available as Retro Robot.

## State

Host-automatable parameter indices are append-only and defined in `EParams`. The custom state chunk stores a schema version, phrase, selected pack ID/version, deterministic random seed, restart behavior, and all parameter values. A missing saved pack leaves its identity in state, falls back to Bright Singer, and displays a warning.
