# Changelog

All notable changes use semantic versions.

## 1.0.0 — unreleased

- Initial AUv2, VST3, and standalone macOS implementation.
- Monophonic onset/pitch tracking with Bend and Snap behavior.
- Default 13-token Bright Singer built from an original MIT-licensed recorded performance, plus the optional procedural Retro Robot.
- Gently denoised/tuned character-voice preparation, seven hidden formant-compensated pitch zones, smooth cubic playback, warm tone polish, and a 300 ms pitch-confidence hold.
- Strictly monotonic one-to-one guitar pitch mapping across E2–E6; bends never octave-wrap at register boundaries.
- Post-onset pitch confirmation and an input-activity gate reject pick transients, pickup noise, and stale tracked pitches before they can trigger a syllable.
- Six sequencing modes plus a safe voice-pack schema, importer, player, validator, and Paper Robot example.
- Resizable retro-pedal vector UI, deterministic session state, universal builds, CI, and zero-admin unsigned-release installer.
