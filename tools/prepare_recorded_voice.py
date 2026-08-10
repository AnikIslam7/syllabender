#!/usr/bin/env python3
"""Prepare private dry recordings as publishable Syllabender voice assets.

Requires NumPy. Raw performances remain outside Git; this script writes only
the processed attack and sustain WAV files selected for redistribution.
"""

from __future__ import annotations

import argparse
import json
import math
import subprocess
import tempfile
import wave
from pathlib import Path

import numpy as np


SAMPLE_RATE = 48_000
FFT_SIZE = 2048
HOP = 256
TARGET_FORMANT_SHIFT = 3.0
TARGET_RMS_DB = -19.0
SUSTAIN_SECONDS = 1.6
ZONE_ROOTS = (40, 48, 56, 64, 72, 80, 88)
TOKENS = ("ah", "eh", "ee", "oh", "oo", "la", "li", "loo", "na", "nya", "ma", "pa", "ya")
ATTACK_SECONDS = {
    "ah": 0.26, "eh": 0.26, "ee": 0.26, "oh": 0.26, "oo": 0.26,
    "la": 0.46, "li": 0.46, "loo": 0.46, "na": 0.52, "nya": 0.58,
    "ma": 0.52, "pa": 0.46, "ya": 0.52,
}


def read_pcm24(path: Path) -> np.ndarray:
    with wave.open(str(path), "rb") as stream:
        if stream.getnchannels() != 1 or stream.getsampwidth() != 3 or stream.getframerate() != SAMPLE_RATE:
            raise ValueError(f"Expected mono 24-bit {SAMPLE_RATE} Hz PCM: {path}")
        raw = stream.readframes(stream.getnframes())
    bytes_ = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3).astype(np.int32)
    values = bytes_[:, 0] | (bytes_[:, 1] << 8) | (bytes_[:, 2] << 16)
    values = np.where(values & 0x800000, values - 0x1000000, values)
    return values.astype(np.float64) / 8_388_608.0


def write_pcm24(path: Path, samples: np.ndarray) -> None:
    values = np.rint(np.clip(samples, -1.0, 1.0) * 8_388_607.0).astype(np.int32)
    unsigned = values & 0xFFFFFF
    packed = np.empty((len(values), 3), dtype=np.uint8)
    packed[:, 0] = unsigned & 0xFF
    packed[:, 1] = (unsigned >> 8) & 0xFF
    packed[:, 2] = (unsigned >> 16) & 0xFF
    with wave.open(str(path), "wb") as stream:
        stream.setnchannels(1)
        stream.setsampwidth(3)
        stream.setframerate(SAMPLE_RATE)
        stream.writeframes(packed.tobytes())


def stft(samples: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    window = np.sqrt(np.hanning(FFT_SIZE))
    padded = np.pad(samples, (FFT_SIZE // 2, FFT_SIZE // 2))
    count = 1 + max(0, (len(padded) - FFT_SIZE) // HOP)
    frames = np.lib.stride_tricks.as_strided(
        padded,
        shape=(count, FFT_SIZE),
        strides=(padded.strides[0] * HOP, padded.strides[0]),
    ).copy()
    return np.fft.rfft(frames * window, axis=1).T, window


def istft(spectrum: np.ndarray, window: np.ndarray, target_length: int) -> np.ndarray:
    frame_count = spectrum.shape[1]
    length = FFT_SIZE + HOP * max(0, frame_count - 1)
    output = np.zeros(length)
    weight = np.zeros(length)
    frames = np.fft.irfft(spectrum.T, n=FFT_SIZE, axis=1)
    for index, frame in enumerate(frames):
        start = index * HOP
        output[start:start + FFT_SIZE] += frame * window
        weight[start:start + FFT_SIZE] += window * window
    valid = weight > 1e-8
    output[valid] /= weight[valid]
    output = output[FFT_SIZE // 2:]
    if len(output) < target_length:
        return np.pad(output, (0, target_length - len(output)))
    return output[:target_length]


def active_bounds(samples: np.ndarray) -> tuple[int, int]:
    window = int(0.020 * SAMPLE_RATE)
    cumulative = np.concatenate(([0.0], np.cumsum(samples * samples)))
    rms = np.sqrt(np.maximum((cumulative[window:] - cumulative[:-window]) / window, 0.0))
    rms = np.pad(rms, (window // 2, len(samples) - len(rms) - window // 2), mode="edge")
    block = int(0.100 * SAMPLE_RATE)
    blocks = [math.sqrt(float(np.mean(samples[index:index + block] ** 2)) + 1e-20)
              for index in range(0, len(samples) - block + 1, block)]
    noise = float(np.percentile(blocks, 10))
    threshold = max(noise * 4.0, float(np.max(np.abs(samples))) * 0.025, 0.0015)
    active = np.flatnonzero(rms > threshold)
    if not len(active):
        raise ValueError("No voiced region detected")
    return int(active[0]), int(active[-1]) + 1


def denoise(samples: np.ndarray, voice_start: int) -> np.ndarray:
    noise_end = max(int(0.25 * SAMPLE_RATE), voice_start - int(0.15 * SAMPLE_RATE))
    noise_spectrum, _ = stft(samples[:noise_end])
    noise_profile = np.percentile(np.abs(noise_spectrum), 70, axis=1)
    spectrum, window = stft(samples)
    magnitude = np.abs(spectrum)
    phase = np.angle(spectrum)
    # Keep room tone preferable to the metallic modulation produced by heavy
    # spectral subtraction. The recordings are already clean enough for a
    # conservative pass.
    gain = np.clip(1.0 - 0.62 * noise_profile[:, None] / np.maximum(magnitude, 1e-9), 0.58, 1.0)
    gain[1:-1] = (gain[:-2] + 2.0 * gain[1:-1] + gain[2:]) * 0.25
    for frame in range(1, gain.shape[1]):
        gain[:, frame] = 0.84 * gain[:, frame - 1] + 0.16 * gain[:, frame]
    return istft(magnitude * gain * np.exp(1j * phase), window, len(samples))


def high_pass(samples: np.ndarray, cutoff: float = 75.0) -> np.ndarray:
    coefficient = math.exp(-2.0 * math.pi * cutoff / SAMPLE_RATE)
    output = np.empty_like(samples)
    previous_input = 0.0
    previous_output = 0.0
    for index, value in enumerate(samples):
        current = coefficient * (previous_output + value - previous_input)
        output[index] = current
        previous_input = value
        previous_output = current
    return output


def estimate_pitch(frame: np.ndarray) -> float | None:
    frame = (frame - np.mean(frame)) * np.hanning(len(frame))
    fft_length = 1 << (2 * len(frame) - 1).bit_length()
    spectrum = np.fft.rfft(frame, fft_length)
    correlation = np.fft.irfft(spectrum * np.conj(spectrum), fft_length)[:len(frame)]
    if correlation[0] <= 1e-12:
        return None
    correlation /= correlation[0]
    low = int(SAMPLE_RATE / 400.0)
    high = min(int(SAMPLE_RATE / 70.0), len(correlation) - 2)
    peaks = np.where((correlation[low:high] > correlation[low - 1:high - 1]) &
                     (correlation[low:high] >= correlation[low + 1:high + 1]))[0] + low
    if not len(peaks):
        return None
    strongest = peaks[np.argmax(correlation[peaks])]
    candidates = peaks[correlation[peaks] >= max(0.30, correlation[strongest] * 0.88)]
    lag = int(candidates[0] if len(candidates) else strongest)
    if correlation[lag] < 0.22:
        return None
    return SAMPLE_RATE / lag


def median_pitch(samples: np.ndarray, start: int, end: int) -> float:
    values = []
    first = start + int(0.40 * SAMPLE_RATE)
    last = end - int(0.30 * SAMPLE_RATE) - 4096
    for position in range(first, max(first, last), 2048):
        value = estimate_pitch(samples[position:position + 4096])
        if value is not None:
            values.append(value)
    if not values:
        raise ValueError("Could not determine source pitch")
    return float(np.median(values))


def warm_tone(samples: np.ndarray) -> np.ndarray:
    """Apply a broad warmth lift and gently tame nasal/raspy upper mids."""
    spectrum, window = stft(samples)
    frequencies = np.linspace(0.0, SAMPLE_RATE / 2.0, spectrum.shape[0])
    safe = np.maximum(frequencies, 30.0)
    warmth = 2.4 * np.exp(-0.5 * (np.log2(safe / 360.0) / 0.90) ** 2)
    upper_mid_cut = -4.2 * np.exp(-0.5 * (np.log2(safe / 3900.0) / 0.74) ** 2)
    air_tame = -5.0 / (1.0 + np.exp(-(frequencies - 7200.0) / 900.0))
    gain = 10.0 ** ((warmth + upper_mid_cut + air_tame) / 20.0)
    return istft(spectrum * gain[:, None], window, len(samples))


def soft_compress(samples: np.ndarray) -> np.ndarray:
    """Round peaks without the buzzy edge of a hard limiter."""
    drive = 1.16
    return np.tanh(samples * drive) / np.tanh(drive)


def prepare_source(samples: np.ndarray) -> tuple[np.ndarray, float]:
    voice_start, voice_end = active_bounds(samples)
    source_pitch = median_pitch(samples, voice_start, voice_end)
    samples = denoise(samples, voice_start)
    samples = high_pass(samples)
    pre_roll = int(0.10 * SAMPLE_RATE)
    post_roll = int(0.20 * SAMPLE_RATE)
    samples = samples[max(0, voice_start - pre_roll):min(len(samples), voice_end + post_roll)]
    samples -= float(np.mean(samples[:min(len(samples), int(0.06 * SAMPLE_RATE))]))

    return samples, source_pitch


def split_zone(token: str, samples: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    samples = warm_tone(samples)

    attack_frames = min(len(samples), int(ATTACK_SECONDS[token] * SAMPLE_RATE))
    sustain_start = min(max(attack_frames + int(0.18 * SAMPLE_RATE), int(0.78 * SAMPLE_RATE)),
                        max(0, len(samples) - int(SUSTAIN_SECONDS * SAMPLE_RATE)))
    sustain_frames = int(SUSTAIN_SECONDS * SAMPLE_RATE)
    sustain = samples[sustain_start:sustain_start + sustain_frames].copy()
    if len(sustain) < sustain_frames:
        sustain = np.pad(sustain, (0, sustain_frames - len(sustain)))
    sustain_rms = math.sqrt(float(np.mean(sustain * sustain)) + 1e-20)
    gain = (10.0 ** (TARGET_RMS_DB / 20.0)) / sustain_rms
    samples *= gain
    sustain *= gain
    samples = soft_compress(samples)
    sustain = soft_compress(sustain)
    peak = max(float(np.max(np.abs(samples))), float(np.max(np.abs(sustain))), 1e-9)
    if peak > 10.0 ** (-3.0 / 20.0):
        limiter_gain = (10.0 ** (-3.0 / 20.0)) / peak
        samples *= limiter_gain
        sustain *= limiter_gain

    attack = samples[:attack_frames].copy()
    fade = min(int(0.008 * SAMPLE_RATE), len(attack) // 4)
    if fade:
        attack[:fade] *= np.sin(np.linspace(0.0, math.pi / 2.0, fade)) ** 2
    return attack, sustain


def make_manifest() -> dict:
    tokens = {}
    for token in TOKENS:
        zones = []
        for root in ZONE_ROOTS:
            stem = f"{token}-m{root}"
            zones.append({
                "attack": f"samples/{stem}-attack.wav",
                "sustain": f"samples/{stem}-sustain.wav",
                "root_note": root,
                "loop_start": 0,
                "loop_end": int(SUSTAIN_SECONDS * SAMPLE_RATE),
                "gain_db": 0,
            })
        tokens[token] = {"zones": zones}
    return {
        "schema_version": 1,
        "id": "io.github.anikislam7.syllabender.brightsinger",
        "name": "Bright Singer",
        "version": "1.1.0",
        "author": "AnikIslam7",
        "license": "MIT",
        "tokens": tokens,
        "groups": {
            "scat": ["la", "li", "loo", "ah", "pa"],
            "random": list(TOKENS),
        },
    }


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--zone-tool", type=Path, required=True)
    args = parser.parse_args()
    output = args.output / "samples"
    output.mkdir(parents=True, exist_ok=True)
    if not args.zone_tool.is_file():
        raise ValueError(f"Voice-zone renderer not found: {args.zone_tool}")
    with tempfile.TemporaryDirectory(prefix="syllabender-voice-") as temporary:
        temporary = Path(temporary)
        for token in TOKENS:
            source, source_pitch = prepare_source(read_pcm24(args.source / f"{token}.wav"))
            source_path = temporary / f"{token}-source.wav"
            write_pcm24(source_path, source)
            source_midi = 69.0 + 12.0 * math.log2(source_pitch / 440.0)
            for root in ZONE_ROOTS:
                rendered_path = temporary / f"{token}-m{root}.wav"
                subprocess.run([
                    str(args.zone_tool.resolve()), str(source_path), str(rendered_path),
                    str(root - source_midi), str(TARGET_FORMANT_SHIFT), str(source_pitch),
                ], check=True)
                attack, sustain = split_zone(token, read_pcm24(rendered_path))
                stem = f"{token}-m{root}"
                write_pcm24(output / f"{stem}-attack.wav", attack)
                write_pcm24(output / f"{stem}-sustain.wav", sustain)
            print(f"{token:>3}: source {source_pitch:6.1f} Hz -> {len(ZONE_ROOTS)} pitch zones")
    with (args.output / "manifest.json").open("w", encoding="utf-8") as stream:
        json.dump(make_manifest(), stream, indent=2)
        stream.write("\n")


if __name__ == "__main__":
    main()
