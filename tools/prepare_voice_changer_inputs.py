#!/usr/bin/env python3
"""Render full-note, exact-pitch WAV inputs for a voice-conversion service."""

from __future__ import annotations

import argparse
import math
import subprocess
import tempfile
from pathlib import Path

from prepare_recorded_voice import prepare_source, read_pcm24, write_pcm24


DEFAULT_TOKENS = ("ah", "la", "nya")
DEFAULT_ROOTS = (64,)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path, help="Directory containing mono 48 kHz PCM24 token WAVs")
    parser.add_argument("output", type=Path)
    parser.add_argument("--zone-tool", type=Path, required=True)
    parser.add_argument("--tokens", nargs="+", default=DEFAULT_TOKENS)
    parser.add_argument("--roots", nargs="+", type=int, default=DEFAULT_ROOTS)
    args = parser.parse_args()

    if not args.zone_tool.is_file():
        raise ValueError(f"Voice-zone renderer not found: {args.zone_tool}")
    args.output.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="syllabender-voice-changer-") as temporary:
        temporary_root = Path(temporary)
        for token in args.tokens:
            samples, source_pitch = prepare_source(read_pcm24(args.source / f"{token}.wav"))
            prepared_source = temporary_root / f"{token}.wav"
            write_pcm24(prepared_source, samples)
            source_midi = 69.0 + 12.0 * math.log2(source_pitch / 440.0)

            for root in args.roots:
                destination = args.output / f"{token}_m{root}.wav"
                subprocess.run([
                    str(args.zone_tool.resolve()),
                    str(prepared_source),
                    str(destination),
                    str(root - source_midi),
                    "0.0",
                    str(source_pitch),
                ], check=True)
                print(f"{destination}: MIDI {root}")


if __name__ == "__main__":
    main()
