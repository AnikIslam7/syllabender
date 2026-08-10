# Changelog

All notable changes use semantic versions.

## 1.0.0 — unreleased

- Initial AUv2, VST3, and standalone macOS implementation.
- Monophonic onset/pitch tracking with Bend and Snap behavior.
- Default 13-token Bright Singer built from an original MIT-licensed recorded performance, plus the optional procedural Retro Robot.
- Gently denoised/tuned character-voice preparation, seven hidden formant-compensated pitch zones, smooth cubic playback, and warm tone polish.
- Strictly monotonic one-to-one guitar pitch mapping across E2–E6; bends never octave-wrap at register boundaries.
- A 24 ms causal pitch window, post-onset reset/confirmation, and input-activity gate reject pick transients, pickup noise, and the previous note before they can trigger a syllable.
- Sustained-note pitch continuity rejects one-hop octave/harmonic errors, while amplitude-followed gating and correctly timed envelopes stop the voice with the guitar note.
- Quiet, reliably pitched guitar tails remain voiced below the stricter onset gate, and adjacent multisample zones crossfade instead of changing timbre abruptly at their boundary.
- Six sequencing modes plus a safe voice-pack schema, importer, player, validator, and Paper Robot example.
- Resizable retro-pedal vector UI, deterministic session state, universal builds, CI, and zero-admin unsigned-release installer.
