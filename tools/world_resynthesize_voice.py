#!/usr/bin/env python3
"""Render a stable, exact-pitch vocal sustain with the WORLD vocoder.

This is an offline voice-pack authoring tool. It extracts the vocal spectral
envelope and aperiodicity from a short, legally sourced phoneme recording,
removes the source pitch and loudness contour, and resynthesizes a continuous
sustain at an exact MIDI note without repeating a waveform segment.
"""

from __future__ import annotations

import argparse
import math
import wave
from pathlib import Path

import numpy as np

try:
    import pyworld as world
except ImportError as error:
    raise SystemExit(
        "PyWORLD is required. Install tools/requirements-voice.txt in an isolated environment."
    ) from error


def read_mono_wav(path: Path) -> tuple[np.ndarray, int]:
    with wave.open(str(path), "rb") as stream:
        channels = stream.getnchannels()
        width = stream.getsampwidth()
        sample_rate = stream.getframerate()
        compression = stream.getcomptype()
        raw = stream.readframes(stream.getnframes())

    if compression != "NONE" or channels < 1:
        raise ValueError("Expected an uncompressed PCM WAV")
    if width == 2:
        samples = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    elif width == 3:
        bytes_ = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
        values = bytes_[:, 0] | (bytes_[:, 1] << 8) | (bytes_[:, 2] << 16)
        values = np.where(values & 0x800000, values - 0x1000000, values)
        samples = values.astype(np.float64) / 8388608.0
    elif width == 4:
        samples = np.frombuffer(raw, dtype="<i4").astype(np.float64) / 2147483648.0
    else:
        raise ValueError(f"Unsupported PCM width: {width * 8} bits")

    samples = samples.reshape(-1, channels).mean(axis=1)
    if sample_rate < 16000:
        raise ValueError("WORLD requires audio sampled at 16 kHz or higher")
    return np.ascontiguousarray(samples, dtype=np.float64), sample_rate


def write_pcm24(path: Path, samples: np.ndarray, sample_rate: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    values = np.rint(np.clip(samples, -1.0, 1.0) * 8388607.0).astype(np.int32)
    unsigned = values & 0xFFFFFF
    packed = np.empty((len(values), 3), dtype=np.uint8)
    packed[:, 0] = unsigned & 0xFF
    packed[:, 1] = (unsigned >> 8) & 0xFF
    packed[:, 2] = (unsigned >> 16) & 0xFF
    with wave.open(str(path), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(3)
        stream.setframerate(sample_rate)
        stream.writeframes(packed.tobytes())


def longest_true_run(mask: np.ndarray) -> tuple[int, int]:
    padded = np.pad(mask.astype(np.int8), (1, 1))
    changes = np.flatnonzero(np.diff(padded))
    runs = changes.reshape(-1, 2)
    if not len(runs):
        raise ValueError("No sustained voiced region was detected")
    lengths = runs[:, 1] - runs[:, 0]
    best = runs[int(np.argmax(lengths))]
    return int(best[0]), int(best[1])


def moving_average(values: np.ndarray, radius: int) -> np.ndarray:
    if radius <= 0 or len(values) < 3:
        return values.copy()
    padded = np.pad(values, ((radius, radius), (0, 0)), mode="edge")
    cumulative = np.vstack((np.zeros((1, values.shape[1])), np.cumsum(padded, axis=0)))
    width = radius * 2 + 1
    return (cumulative[width:] - cumulative[:-width]) / width


def interpolate_frames(values: np.ndarray, output_frames: int) -> np.ndarray:
    if len(values) == 1:
        return np.repeat(values, output_frames, axis=0)
    source_positions = np.linspace(0.0, 1.0, len(values))
    output_positions = np.linspace(0.0, 1.0, output_frames)
    result = np.empty((output_frames, values.shape[1]), dtype=np.float64)
    for bin_index in range(values.shape[1]):
        result[:, bin_index] = np.interp(output_positions, source_positions, values[:, bin_index])
    return result


def midi_frequency(note: float) -> float:
    return 440.0 * 2.0 ** ((note - 69.0) / 12.0)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--midi", type=float, default=64.0)
    parser.add_argument("--duration", type=float, default=3.0)
    parser.add_argument("--frame-period-ms", type=float, default=5.0)
    parser.add_argument("--spectral-motion", type=float, default=0.30,
                        help="0 freezes the median timbre; 1 keeps all source spectral movement")
    args = parser.parse_args()

    if args.duration < 0.25:
        raise ValueError("Duration must be at least 0.25 seconds")
    spectral_motion = float(np.clip(args.spectral_motion, 0.0, 1.0))
    samples, sample_rate = read_mono_wav(args.input)
    samples -= float(np.mean(samples))

    raw_f0, time_axis = world.dio(
        samples,
        sample_rate,
        f0_floor=65.0,
        f0_ceil=1400.0,
        frame_period=args.frame_period_ms,
    )
    source_f0 = world.stonemask(samples, raw_f0, time_axis, sample_rate)
    spectrum = world.cheaptrick(samples, source_f0, time_axis, sample_rate)
    aperiodicity = world.d4c(samples, source_f0, time_axis, sample_rate)

    voiced = (source_f0 >= 65.0) & (source_f0 <= 1400.0)
    run_start, run_end = longest_true_run(voiced)
    run_length = run_end - run_start
    trim = min(max(2, int(round(0.08 * run_length))), max(0, run_length // 3))
    sustain_start = run_start + trim
    sustain_end = run_end - trim
    if sustain_end - sustain_start < 8:
        sustain_start, sustain_end = run_start, run_end

    source_spectrum = np.maximum(spectrum[sustain_start:sustain_end], 1e-12)
    source_aperiodicity = np.clip(aperiodicity[sustain_start:sustain_end], 0.0, 1.0)
    source_pitch_values = source_f0[sustain_start:sustain_end]

    # Remove source loudness pulses before preserving its spectral motion.
    frame_energy = np.maximum(np.sum(source_spectrum[:, 1:], axis=1), 1e-12)
    target_energy = float(np.median(frame_energy))
    source_spectrum *= (target_energy / frame_energy)[:, None]

    log_spectrum = np.log(source_spectrum)
    log_spectrum = moving_average(log_spectrum, radius=5)
    median_log_spectrum = np.median(log_spectrum, axis=0, keepdims=True)
    log_spectrum = median_log_spectrum + spectral_motion * (log_spectrum - median_log_spectrum)

    output_frames = max(2, int(math.ceil(args.duration * 1000.0 / args.frame_period_ms)) + 1)
    output_spectrum = np.exp(interpolate_frames(log_spectrum, output_frames))
    # A stationary median noise envelope avoids breath pumping while retaining
    # the source voice's natural voiced/aperiodic balance.
    median_aperiodicity = np.median(source_aperiodicity, axis=0, keepdims=True)
    output_aperiodicity = np.repeat(median_aperiodicity, output_frames, axis=0)
    target_f0 = midi_frequency(args.midi)
    output_f0 = np.full(output_frames, target_f0, dtype=np.float64)

    rendered = world.synthesize(
        output_f0,
        output_spectrum,
        output_aperiodicity,
        sample_rate,
        frame_period=args.frame_period_ms,
    )
    target_samples = int(round(args.duration * sample_rate))
    if len(rendered) < target_samples:
        rendered = np.pad(rendered, (0, target_samples - len(rendered)))
    else:
        rendered = rendered[:target_samples]

    fade = min(int(round(0.035 * sample_rate)), len(rendered) // 4)
    if fade:
        ramp = np.sin(np.linspace(0.0, math.pi / 2.0, fade)) ** 2
        rendered[:fade] *= ramp
        rendered[-fade:] *= ramp[::-1]
    rms = math.sqrt(float(np.mean(rendered * rendered)) + 1e-20)
    rendered *= (10.0 ** (-20.0 / 20.0)) / max(rms, 1e-9)
    peak = float(np.max(np.abs(rendered)))
    if peak > 10.0 ** (-3.0 / 20.0):
        rendered *= (10.0 ** (-3.0 / 20.0)) / peak

    write_pcm24(args.output, rendered, sample_rate)
    median_source_f0 = float(np.median(source_pitch_values))
    print(f"source voiced region: {time_axis[sustain_start]:.3f}-{time_axis[sustain_end - 1]:.3f} s")
    print(f"source median pitch: {median_source_f0:.2f} Hz")
    print(f"rendered target: MIDI {args.midi:g}, {target_f0:.2f} Hz, {args.duration:.2f} s")
    print(args.output)


if __name__ == "__main__":
    main()
