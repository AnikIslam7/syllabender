#!/usr/bin/env python3
"""Prepare private dry recordings as publishable Syllabender voice assets.

Requires NumPy. Raw performances remain outside Git; this script writes only
the processed attack and sustain WAV files selected for redistribution.
"""

from __future__ import annotations

import argparse
import math
import wave
from pathlib import Path

import numpy as np


SAMPLE_RATE = 48_000
FFT_SIZE = 2048
HOP = 256
TARGET_FREQUENCY = 130.812783  # C3 / MIDI 48; close to the recorded performances
TARGET_FORMANT_SHIFT = 4.0
TARGET_RMS_DB = -18.0
SUSTAIN_SECONDS = 1.6
TOKENS = ("ah", "eh", "ee", "oh", "oo", "la", "li", "loo", "na", "nya", "ma", "pa", "ya")
ATTACK_SECONDS = {
    "ah": 0.16, "eh": 0.16, "ee": 0.16, "oh": 0.16, "oo": 0.16,
    "la": 0.22, "li": 0.22, "loo": 0.22, "na": 0.24, "nya": 0.28,
    "ma": 0.24, "pa": 0.22, "ya": 0.24,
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


def phase_vocoder_stretch(samples: np.ndarray, rate: float, target_length: int) -> np.ndarray:
    spectrum, window = stft(samples)
    time_steps = np.arange(0.0, spectrum.shape[1] - 1, rate)
    phase_advance = 2.0 * math.pi * HOP * np.arange(spectrum.shape[0]) / FFT_SIZE
    phase = np.angle(spectrum[:, 0])
    output = np.empty((spectrum.shape[0], len(time_steps)), dtype=np.complex128)
    for output_index, step in enumerate(time_steps):
        source_index = int(math.floor(step))
        fraction = step - source_index
        first = spectrum[:, source_index]
        second = spectrum[:, source_index + 1]
        magnitude = (1.0 - fraction) * np.abs(first) + fraction * np.abs(second)
        difference = np.angle(second) - np.angle(first) - phase_advance
        difference -= 2.0 * math.pi * np.round(difference / (2.0 * math.pi))
        phase += phase_advance + difference
        output[:, output_index] = magnitude * np.exp(1j * phase)
    return istft(output, window, target_length)


def pitch_shift(samples: np.ndarray, semitones: float) -> np.ndarray:
    ratio = 2.0 ** (semitones / 12.0)
    compressed_length = max(FFT_SIZE * 2, int(round(len(samples) / ratio)))
    positions = np.linspace(0.0, len(samples) - 1.0, compressed_length)
    compressed = np.interp(positions, np.arange(len(samples)), samples)
    return phase_vocoder_stretch(compressed, 1.0 / ratio, len(samples))


def move_formants(samples: np.ndarray, semitones: float) -> np.ndarray:
    spectrum, window = stft(samples)
    magnitude = np.maximum(np.abs(spectrum), 1e-9)
    phase = np.angle(spectrum)
    cepstrum = np.fft.irfft(np.log(magnitude).T, n=FFT_SIZE, axis=1)
    liftered = np.zeros_like(cepstrum)
    cutoff = 52
    liftered[:, :cutoff] = cepstrum[:, :cutoff]
    liftered[:, -cutoff + 1:] = cepstrum[:, -cutoff + 1:]
    envelope = np.exp(np.fft.rfft(liftered, n=FFT_SIZE, axis=1).real).T
    residual = magnitude / np.maximum(envelope, 1e-7)
    frequencies = np.linspace(0.0, SAMPLE_RATE / 2.0, envelope.shape[0])
    factor = 2.0 ** (semitones / 12.0)
    source_frequencies = np.clip(frequencies / factor, 0.0, frequencies[-1])
    moved = np.empty_like(envelope)
    for frame in range(envelope.shape[1]):
        moved[:, frame] = np.interp(source_frequencies, frequencies, envelope[:, frame])
    return istft(residual * moved * np.exp(1j * phase), window, len(samples))


def warm_tone(samples: np.ndarray) -> np.ndarray:
    """Apply a broad warmth lift and gently tame nasal/raspy upper mids."""
    spectrum, window = stft(samples)
    frequencies = np.linspace(0.0, SAMPLE_RATE / 2.0, spectrum.shape[0])
    safe = np.maximum(frequencies, 30.0)
    warmth = 1.7 * np.exp(-0.5 * (np.log2(safe / 340.0) / 0.85) ** 2)
    upper_mid_cut = -2.8 * np.exp(-0.5 * (np.log2(safe / 3800.0) / 0.72) ** 2)
    air_tame = -3.5 / (1.0 + np.exp(-(frequencies - 7200.0) / 900.0))
    gain = 10.0 ** ((warmth + upper_mid_cut + air_tame) / 20.0)
    return istft(spectrum * gain[:, None], window, len(samples))


def soft_compress(samples: np.ndarray) -> np.ndarray:
    """Round peaks without the buzzy edge of a hard limiter."""
    drive = 1.28
    return np.tanh(samples * drive) / np.tanh(drive)


def prepare(token: str, samples: np.ndarray) -> tuple[np.ndarray, np.ndarray, float]:
    voice_start, voice_end = active_bounds(samples)
    source_pitch = median_pitch(samples, voice_start, voice_end)
    samples = denoise(samples, voice_start)
    samples = high_pass(samples)
    pre_roll = int(0.10 * SAMPLE_RATE)
    post_roll = int(0.20 * SAMPLE_RATE)
    samples = samples[max(0, voice_start - pre_roll):min(len(samples), voice_end + post_roll)]
    samples -= float(np.mean(samples[:min(len(samples), int(0.06 * SAMPLE_RATE))]))

    pitch_semitones = 12.0 * math.log2(TARGET_FREQUENCY / source_pitch)
    samples = pitch_shift(samples, pitch_semitones)
    samples = move_formants(samples, TARGET_FORMANT_SHIFT - pitch_semitones)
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
    return attack, sustain, source_pitch


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    output = args.output / "samples"
    output.mkdir(parents=True, exist_ok=True)
    for token in TOKENS:
        attack, sustain, source_pitch = prepare(token, read_pcm24(args.source / f"{token}.wav"))
        write_pcm24(output / f"{token}-attack.wav", attack)
        write_pcm24(output / f"{token}-sustain.wav", sustain)
        correction = 12.0 * math.log2(TARGET_FREQUENCY / source_pitch)
        print(f"{token:>3}: source {source_pitch:6.1f} Hz, correction {correction:+5.2f} st, "
              f"attack {len(attack) / SAMPLE_RATE:.2f} s, sustain {len(sustain) / SAMPLE_RATE:.2f} s")


if __name__ == "__main__":
    main()
