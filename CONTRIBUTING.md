# Contributing

Issues and pull requests are welcome. Keep changes focused on the original, monophonic guitar-to-robotic-voice product and include tests for DSP, parser, state, or pack-loader behavior where practical.

Before opening a pull request:

```bash
cmake --preset core-debug
cmake --build --preset core-debug --parallel
ctest --preset core-debug
```

Audio-thread code must not allocate, access files, lock, log, or call the UI/runtime. Host parameter enum entries are append-only because existing DAW automation depends on their indices.

Do not contribute copyrighted character art, extracted pedal/voice samples, proprietary model data, credentials, certificates, or signing secrets. By contributing original code or assets, you agree they may be distributed under the repository's MIT License; clearly identify any compatible third-party material and retain its notices.
