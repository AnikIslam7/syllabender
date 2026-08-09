# Performance snapshot

Local universal Release benchmark on 2026-08-09:

| Machine | Configuration | Simulated audio | Wall time | Approx. one-core load |
|---|---:|---:|---:|---:|
| MacBook Air (Apple M2, 16 GB) | 48 kHz / 64 samples | 30.0 s | 0.94 s | 3.12% |

The benchmark renders a continuously pitch-bent, harmonically rich synthetic guitar input through the complete tracking, sequencing, and Bright Singer pitch-synchronous sample path in 64-sample blocks. It processed audio at 32.03× real time and is below the v1 target of 5% on this machine.

Reproduce it with:

```bash
cmake --preset macos-universal
cmake --build --preset macos-universal --target syllabender_benchmark --parallel
build/macos-universal/syllabender_benchmark
```

This isolates engine cost; it does not replace Logic Pro, CoreAudio round-trip, or long-session measurements. Host-level results should be recorded separately for every release candidate.
