# Validation and performance

## Automated checks

`ctest` covers pitch accuracy at E2, A2, A3, A4, A5, and E6 (including 44.1/48/96 kHz checks); onset retriggering; the A2/E2 first-output limits; bend-versus-repick phrase behavior; quiet-tail sustain/release timing; harmonic-balance pitch stability; previous-note window reset; B3/D4 zone interpolation; 256-token phrase limits; deterministic random reset; procedural and recorded-singer output; counted zero-allocation render callbacks; attack/sustain transitions; valid-pack decoding; hostile traversal rejection; and validation of both bundled packs.

```bash
cmake --preset core-debug
cmake --build --preset core-debug --parallel
ctest --preset core-debug
```

Run the same tests in the Universal Release tree:

```bash
ctest --test-dir build/macos-universal --output-on-failure
```

## Plug-in validation

After installing the release build into the user plug-in directories:

```bash
auval -v aufx Sylb Ank7 -strict
pluginval --validate-in-process --strictness-level 10 \
  "$HOME/Library/Audio/Plug-Ins/VST3/Syllabender.vst3"
```

Also test the AU in the current Logic Pro and the VST3 in pluginval or a VST3 host.

## Manual fixture matrix

At 44.1, 48, 88.2, and 96 kHz, test buffers 32, 64, 128, 256, and 1024 with:

- clean DI notes across E2–E6;
- slow/fast bends and vibrato;
- repeated picks on one pitch;
- hammer-ons and slides without a new pick;
- palm mutes, muted strings, chords, silence, clipping, and noisy pickups;
- transport stop/start with Restart on Play both enabled and disabled;
- session save/reopen with built-in, installed, and deliberately missing packs.

Measure first audible output, settled cents error, CPU, allocations, and memory. A release candidate is not v1.0 until it meets the acceptance thresholds in the PRD, survives a 30-minute stress session, and passes a fresh-user installation test. Record the machine/host versions and results in the GitHub release notes; do not substitute synthetic unit-test results for guitar/host measurements.

## Repository audit

Before tagging, review tracked files and release contents for credentials, signing secrets, proprietary voice material, third-party notices, both Mach-O architectures, and SHA-256 files.
