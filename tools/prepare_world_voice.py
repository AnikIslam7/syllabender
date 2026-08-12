#!/usr/bin/env python3
"""Build a consonant-aware, multisampled Syllabender pack with WORLD.

The input directory must contain one legally sourced mono PCM WAV for each
supported token. WORLD preserves the beginning of each utterance for its
consonant articulation, then creates a stable vowel sustain at every declared
pitch-zone root. The resulting samples require no vocoder work in the real-time
audio callback.
"""

from __future__ import annotations

import argparse
import json
import math
from dataclasses import dataclass
from pathlib import Path

import numpy as np
import pyworld as world

from world_resynthesize_voice import (
    longest_true_run,
    midi_frequency,
    moving_average,
    read_mono_wav,
    write_pcm24,
)


TOKENS = ("ah", "eh", "ee", "oh", "oo", "la", "li", "loo", "na", "nya", "ma", "pa", "ya")
ZONE_ROOTS = (40, 48, 56, 64, 72, 80, 88)
ATTACK_SECONDS = {
    "ah": 0.22,
    "eh": 0.22,
    "ee": 0.16,
    "oh": 0.22,
    "oo": 0.22,
    "la": 0.34,
    "li": 0.22,
    "loo": 0.22,
    "na": 0.38,
    "nya": 0.16,
    "ma": 0.38,
    "pa": 0.34,
    "ya": 0.14,
}
REPAIRED_VOICED_ATTACKS = frozenset(("ee", "li", "loo", "nya", "ya"))
SUSTAIN_REFERENCE = {
    # These generated clips contain a cough-like vowel texture. Reuse an
    # already-accepted matching vowel from the same designed character instead
    # of attempting to smooth the defective material into acceptability.
    "ee": "li",
    "nya": "ah",
    "ya": "ah",
}


@dataclass(frozen=True)
class Analysis:
    samples: np.ndarray
    sample_rate: int
    frame_period_ms: float
    time_axis: np.ndarray
    f0: np.ndarray
    spectrum: np.ndarray
    aperiodicity: np.ndarray
    active_start: int
    active_end: int
    sustain_start: int
    sustain_end: int


def active_bounds(samples: np.ndarray, sample_rate: int) -> tuple[int, int]:
    """Find audible bounds while retaining low-level consonant articulation."""
    frame_size = max(32, int(round(0.012 * sample_rate)))
    hop = max(16, int(round(0.004 * sample_rate)))
    if len(samples) <= frame_size:
        return 0, len(samples)
    positions = np.arange(0, len(samples) - frame_size + 1, hop)
    rms = np.array([
        math.sqrt(float(np.mean(samples[position:position + frame_size] ** 2)) + 1e-20)
        for position in positions
    ])
    noise_floor = float(np.percentile(rms, 10.0))
    threshold = max(noise_floor * 2.5, float(np.max(rms)) * 0.018, 1e-5)
    active = np.flatnonzero(rms >= threshold)
    if not len(active):
        raise ValueError("No audible source region was detected")
    pre_roll = int(round(0.018 * sample_rate))
    post_roll = int(round(0.040 * sample_rate))
    start = max(0, int(positions[active[0]]) - pre_roll)
    end = min(len(samples), int(positions[active[-1]]) + frame_size + post_roll)
    return start, end


def analyze(path: Path, frame_period_ms: float) -> Analysis:
    samples, sample_rate = read_mono_wav(path)
    samples = samples - float(np.mean(samples))
    active_start, active_end = active_bounds(samples, sample_rate)

    raw_f0, time_axis = world.dio(
        samples,
        sample_rate,
        f0_floor=65.0,
        f0_ceil=1400.0,
        frame_period=frame_period_ms,
    )
    f0 = world.stonemask(samples, raw_f0, time_axis, sample_rate)
    spectrum = world.cheaptrick(samples, f0, time_axis, sample_rate)
    aperiodicity = world.d4c(samples, f0, time_axis, sample_rate)

    voiced = (f0 >= 65.0) & (f0 <= 1400.0)
    run_start, run_end = longest_true_run(voiced)
    run_length = run_end - run_start
    trim = min(max(2, int(round(0.08 * run_length))), max(0, run_length // 3))
    sustain_start = run_start + trim
    sustain_end = run_end - trim
    if sustain_end - sustain_start < 8:
        sustain_start, sustain_end = run_start, run_end

    return Analysis(
        samples=samples,
        sample_rate=sample_rate,
        frame_period_ms=frame_period_ms,
        time_axis=time_axis,
        f0=f0,
        spectrum=spectrum,
        aperiodicity=aperiodicity,
        active_start=active_start,
        active_end=active_end,
        sustain_start=sustain_start,
        sustain_end=sustain_end,
    )


def loop_interpolate_frames(values: np.ndarray, output_frames: int) -> np.ndarray:
    """Interpolate a subtle forward/reverse timbre path with matching ends."""
    if len(values) == 1:
        return np.repeat(values, output_frames, axis=0)
    phase = np.linspace(0.0, 2.0, output_frames, endpoint=False)
    positions = np.where(phase <= 1.0, phase, 2.0 - phase)
    source_positions = np.linspace(0.0, 1.0, len(values))
    result = np.empty((output_frames, values.shape[1]), dtype=np.float64)
    for bin_index in range(values.shape[1]):
        result[:, bin_index] = np.interp(positions, source_positions, values[:, bin_index])
    return result


def stable_sustain_frames(
    analysis: Analysis,
    output_frames: int,
    spectral_motion: float,
) -> tuple[np.ndarray, np.ndarray]:
    source_spectrum = np.maximum(
        analysis.spectrum[analysis.sustain_start:analysis.sustain_end], 1e-12
    ).copy()
    source_aperiodicity = np.clip(
        analysis.aperiodicity[analysis.sustain_start:analysis.sustain_end], 0.0, 1.0
    )

    # Remove source amplitude pulsing before retaining any timbral movement.
    frame_energy = np.maximum(np.sum(source_spectrum[:, 1:], axis=1), 1e-12)
    source_spectrum *= (float(np.median(frame_energy)) / frame_energy)[:, None]
    log_spectrum = moving_average(np.log(source_spectrum), radius=5)
    median_log_spectrum = np.median(log_spectrum, axis=0, keepdims=True)
    log_spectrum = median_log_spectrum + spectral_motion * (log_spectrum - median_log_spectrum)

    spectrum = np.exp(loop_interpolate_frames(log_spectrum, output_frames))
    median_aperiodicity = np.median(source_aperiodicity, axis=0, keepdims=True)
    aperiodicity = np.repeat(median_aperiodicity, output_frames, axis=0)
    return spectrum, aperiodicity


def shift_spectral_envelope(
    spectrum: np.ndarray,
    sample_rate: int,
    semitones: float,
) -> np.ndarray:
    """Move formants without changing the WORLD excitation pitch."""
    if abs(semitones) < 1e-9:
        return spectrum.copy()
    ratio = 2.0 ** (semitones / 12.0)
    frequencies = np.linspace(0.0, sample_rate / 2.0, spectrum.shape[1])
    source_frequencies = frequencies / ratio
    shifted = np.empty_like(spectrum)
    for frame in range(len(spectrum)):
        shifted[frame] = np.interp(
            source_frequencies,
            frequencies,
            spectrum[frame],
            left=spectrum[frame, 0],
            right=spectrum[frame, -1],
        )
    return shifted


def render_attack(
    token: str,
    analysis: Analysis,
    target_f0: float,
    sustain_spectrum: np.ndarray,
    sustain_aperiodicity: np.ndarray,
    formant_shift: float,
) -> np.ndarray:
    if token == "ee":
        # The generated /ee/ begins with a breathy region that WORLD mistakes
        # for an unvoiced consonant. It is a vowel-only token, so derive its
        # onset directly from the already-approved stationary vowel envelope.
        frame_count = max(
            3, int(math.ceil(ATTACK_SECONDS[token] * 1000.0 / analysis.frame_period_ms)) + 1
        )
        spectrum = sustain_spectrum[:frame_count].copy()
        aperiodicity = sustain_aperiodicity[:frame_count].copy()
        output_f0 = np.full(frame_count, target_f0, dtype=np.float64)
        rendered = world.synthesize(
            output_f0,
            np.ascontiguousarray(spectrum, dtype=np.float64),
            np.ascontiguousarray(aperiodicity, dtype=np.float64),
            analysis.sample_rate,
            frame_period=analysis.frame_period_ms,
        )
        fade = min(int(round(0.020 * analysis.sample_rate)), len(rendered) // 4)
        if fade:
            rendered[:fade] *= np.sin(np.linspace(0.0, math.pi / 2.0, fade)) ** 2
        return rendered

    start_seconds = analysis.active_start / analysis.sample_rate
    start_frame = int(np.searchsorted(analysis.time_axis, start_seconds, side="left"))
    requested_end = start_seconds + ATTACK_SECONDS[token]
    end_frame = int(np.searchsorted(analysis.time_axis, requested_end, side="right"))
    end_frame = min(max(start_frame + 3, end_frame), len(analysis.f0))

    spectrum = np.maximum(analysis.spectrum[start_frame:end_frame], 1e-12).copy()
    spectrum = shift_spectral_envelope(spectrum, analysis.sample_rate, formant_shift)
    aperiodicity = np.clip(analysis.aperiodicity[start_frame:end_frame], 0.0, 1.0).copy()
    source_f0 = analysis.f0[start_frame:end_frame]
    if token in REPAIRED_VOICED_ATTACKS:
        # /l/, /n/, and /j/ are voiced consonants. DIO's false unvoiced gaps
        # created the cough-like stop/restart in these short generated clips.
        output_f0 = np.full(len(source_f0), target_f0, dtype=np.float64)
        smoothing_radius = 4 if token in ("nya", "ya") else 2
        spectrum = np.exp(moving_average(np.log(spectrum), radius=smoothing_radius))
        aperiodicity = moving_average(aperiodicity, radius=smoothing_radius)
    else:
        output_f0 = np.where(source_f0 >= 65.0, target_f0, 0.0)

    # A voiced source may contain isolated missed-pitch frames. Bridge only
    # gaps surrounded by voiced material; true unvoiced consonants remain.
    for index in range(1, len(output_f0) - 1):
        if output_f0[index] == 0.0 and output_f0[index - 1] > 0.0 and output_f0[index + 1] > 0.0:
            output_f0[index] = target_f0

    # Meet the stationary vowel sustain before the engine's 30 ms crossfade.
    blend_frames = min(12, len(spectrum))
    if blend_frames:
        for offset in range(blend_frames):
            mix = (offset + 1) / blend_frames
            index = len(spectrum) - blend_frames + offset
            spectrum[index] = np.exp(
                np.log(spectrum[index]) * (1.0 - mix)
                + np.log(np.maximum(sustain_spectrum[0], 1e-12)) * mix
            )
            aperiodicity[index] = (
                aperiodicity[index] * (1.0 - mix) + sustain_aperiodicity[0] * mix
            )
            output_f0[index] = target_f0

    rendered = world.synthesize(
        np.ascontiguousarray(output_f0, dtype=np.float64),
        np.ascontiguousarray(spectrum, dtype=np.float64),
        np.ascontiguousarray(aperiodicity, dtype=np.float64),
        analysis.sample_rate,
        frame_period=analysis.frame_period_ms,
    )
    fade = min(int(round(0.008 * analysis.sample_rate)), len(rendered) // 4)
    if fade:
        rendered[:fade] *= np.sin(np.linspace(0.0, math.pi / 2.0, fade)) ** 2
    return rendered


def render_clean_y_attack(
    token: str,
    target_f0: float,
    end_spectrum: np.ndarray,
    end_aperiodicity: np.ndarray,
    formant_shift: float,
    references: dict[str, Analysis],
) -> np.ndarray:
    """Synthesize clean /j/ and /nj/ articulations from accepted material."""
    ah_analysis = references["ah"]
    ee_analysis = references["li"]
    start_spectrum, start_aperiodicity = stable_sustain_frames(
        ee_analysis, 1, spectral_motion=0.0
    )
    start_spectrum = shift_spectral_envelope(
        start_spectrum, ah_analysis.sample_rate, formant_shift
    )
    start_spectrum = start_spectrum[0]
    start_aperiodicity = start_aperiodicity[0]
    end_spectrum_frame = end_spectrum[0]
    end_aperiodicity_frame = end_aperiodicity[0]

    # Match the /ee/ and /ah/ envelope energy so the glide changes vowel shape,
    # not loudness.
    start_energy = max(float(np.sum(start_spectrum[1:])), 1e-12)
    end_energy = max(float(np.sum(end_spectrum_frame[1:])), 1e-12)
    start_spectrum *= end_energy / start_energy

    glide_frames = max(
        8, int(math.ceil(0.115 * 1000.0 / ah_analysis.frame_period_ms)) + 1
    )
    phase = np.linspace(0.0, 1.0, glide_frames)
    phase = phase * phase * (3.0 - 2.0 * phase)
    glide_spectrum = np.exp(
        np.log(np.maximum(start_spectrum, 1e-12))[None, :] * (1.0 - phase[:, None])
        + np.log(np.maximum(end_spectrum_frame, 1e-12))[None, :] * phase[:, None]
    )
    glide_aperiodicity = (
        start_aperiodicity[None, :] * (1.0 - phase[:, None])
        + end_aperiodicity_frame[None, :] * phase[:, None]
    )

    if token == "nya":
        nasal_analysis = references["na"]
        start_seconds = nasal_analysis.active_start / nasal_analysis.sample_rate
        nasal_start = int(np.searchsorted(nasal_analysis.time_axis, start_seconds, side="left"))
        nasal_end = min(
            nasal_analysis.sustain_start,
            nasal_start + max(6, int(round(0.065 * 1000.0 / nasal_analysis.frame_period_ms))),
        )
        nasal_spectrum = np.maximum(
            nasal_analysis.spectrum[nasal_start:nasal_end], 1e-12
        ).copy()
        nasal_spectrum = shift_spectral_envelope(
            nasal_spectrum, nasal_analysis.sample_rate, formant_shift
        )
        nasal_spectrum = np.exp(moving_average(np.log(nasal_spectrum), radius=2))
        nasal_aperiodicity = moving_average(
            np.clip(nasal_analysis.aperiodicity[nasal_start:nasal_end], 0.0, 1.0),
            radius=2,
        )
        # Remove any amplitude pulse from the borrowed nasal and lead it into
        # the same matched-energy glide.
        energies = np.maximum(np.sum(nasal_spectrum[:, 1:], axis=1), 1e-12)
        target_energies = np.linspace(end_energy * 0.55, end_energy, len(nasal_spectrum))
        nasal_spectrum *= (target_energies / energies)[:, None]
        bridge_phase = np.linspace(0.0, 1.0, 5)
        bridge_spectrum = np.exp(
            np.log(np.maximum(nasal_spectrum[-1], 1e-12))[None, :]
            * (1.0 - bridge_phase[:, None])
            + np.log(np.maximum(glide_spectrum[0], 1e-12))[None, :]
            * bridge_phase[:, None]
        )
        bridge_aperiodicity = (
            nasal_aperiodicity[-1][None, :] * (1.0 - bridge_phase[:, None])
            + glide_aperiodicity[0][None, :] * bridge_phase[:, None]
        )
        spectrum = np.concatenate(
            (nasal_spectrum[:-1], bridge_spectrum, glide_spectrum[1:]), axis=0
        )
        aperiodicity = np.concatenate(
            (nasal_aperiodicity[:-1], bridge_aperiodicity, glide_aperiodicity[1:]), axis=0
        )
    else:
        spectrum = glide_spectrum
        aperiodicity = glide_aperiodicity

    rendered = world.synthesize(
        np.full(len(spectrum), target_f0, dtype=np.float64),
        np.ascontiguousarray(spectrum, dtype=np.float64),
        np.ascontiguousarray(aperiodicity, dtype=np.float64),
        ah_analysis.sample_rate,
        frame_period=ah_analysis.frame_period_ms,
    )
    fade = min(int(round(0.014 * ah_analysis.sample_rate)), len(rendered) // 4)
    if fade:
        rendered[:fade] *= np.sin(np.linspace(0.0, math.pi / 2.0, fade)) ** 2
    return rendered


def render_zone(
    token: str,
    analysis: Analysis,
    sustain_analysis: Analysis,
    root: int,
    sustain_seconds: float,
    spectral_motion: float,
    formant_follow: float,
    references: dict[str, Analysis],
) -> tuple[np.ndarray, np.ndarray]:
    output_frames = max(
        2, int(math.ceil(sustain_seconds * 1000.0 / analysis.frame_period_ms)) + 1
    )
    spectrum, aperiodicity = stable_sustain_frames(
        sustain_analysis, output_frames, spectral_motion
    )
    # Static formants sound natural in the middle register, but at E6 the
    # fundamental can sit above the first vowel formant and become weak or
    # ambiguous. Follow part of the played register, smoothly and symmetrically,
    # while preserving the exact approved E4 (MIDI 64) envelope.
    formant_shift = float(np.clip((root - 64) * formant_follow, -5.0, 18.0))
    spectrum = shift_spectral_envelope(spectrum, analysis.sample_rate, formant_shift)
    target_f0 = midi_frequency(root)
    sustain = world.synthesize(
        np.full(output_frames, target_f0, dtype=np.float64),
        np.ascontiguousarray(spectrum, dtype=np.float64),
        np.ascontiguousarray(aperiodicity, dtype=np.float64),
        analysis.sample_rate,
        frame_period=analysis.frame_period_ms,
    )
    target_samples = int(round(sustain_seconds * analysis.sample_rate))
    sustain = sustain[:target_samples] if len(sustain) >= target_samples else np.pad(
        sustain, (0, target_samples - len(sustain))
    )
    if token in ("nya", "ya"):
        attack = render_clean_y_attack(
            token,
            target_f0,
            spectrum,
            aperiodicity,
            formant_shift,
            references,
        )
    else:
        attack = render_attack(
            token, analysis, target_f0, spectrum, aperiodicity, formant_shift
        )

    # Match every token/root on its stable vowel, while keeping consonant
    # dynamics intact. A shared limiter protects noisy/plosive attacks.
    sustain_rms = math.sqrt(float(np.mean(sustain * sustain)) + 1e-20)
    gain = (10.0 ** (-20.0 / 20.0)) / max(sustain_rms, 1e-9)
    attack *= gain
    sustain *= gain
    peak = max(float(np.max(np.abs(attack))), float(np.max(np.abs(sustain))), 1e-9)
    peak_limit = 10.0 ** (-3.0 / 20.0)
    if peak > peak_limit:
        attack *= peak_limit / peak
        sustain *= peak_limit / peak
    return attack, sustain


def make_manifest(sample_rate: int, sustain_seconds: float, version: str, license_name: str) -> dict:
    loop_end = int(round(sample_rate * sustain_seconds))
    tokens = {}
    for token in TOKENS:
        tokens[token] = {
            "zones": [
                {
                    "attack": f"samples/{token}-m{root}-attack.wav",
                    "sustain": f"samples/{token}-m{root}-sustain.wav",
                    "root_note": root,
                    "loop_start": 0,
                    "loop_end": loop_end,
                    "gain_db": 0,
                }
                for root in ZONE_ROOTS
            ]
        }
    return {
        "schema_version": 1,
        "id": "io.github.anikislam7.syllabender.brightsinger",
        "name": "Bright Singer",
        "version": version,
        "author": "AnikIslam7",
        "license": license_name,
        "tokens": tokens,
        "groups": {
            "scat": ["la", "li", "loo", "ah", "pa"],
            "random": list(TOKENS),
        },
    }


def write_metadata(output: Path, license_name: str) -> None:
    (output / "README.md").write_text(
        "# Bright Singer (WORLD evaluation build)\n\n"
        "This local voice bank was resynthesized offline with WORLD from authorized "
        "source audio. It is bundled for private evaluation only until the generated "
        "voice's redistribution terms are documented. Raw source files are excluded.\n",
        encoding="utf-8",
    )


def write_e4_audition(
    output: Path,
    sample_rate: int,
    tokens: tuple[str, ...] = TOKENS,
    filename: str = "bright-singer-world-e4-all-tokens.wav",
) -> Path:
    """Write every token once using the same attack/sustain handoff as playback."""
    pieces = []
    crossfade = int(round(0.030 * sample_rate))
    sustain_length = int(round(0.72 * sample_rate))
    gap = np.zeros(int(round(0.16 * sample_rate)), dtype=np.float64)
    for token in tokens:
        attack, attack_rate = read_mono_wav(
            output / "samples" / f"{token}-m64-attack.wav"
        )
        sustain, sustain_rate = read_mono_wav(
            output / "samples" / f"{token}-m64-sustain.wav"
        )
        if attack_rate != sample_rate or sustain_rate != sample_rate:
            raise ValueError("Audition source sample rates do not match")
        overlap = min(crossfade, len(attack) // 4, len(sustain) // 4)
        joined = attack.copy()
        if overlap:
            mix = np.linspace(0.0, 1.0, overlap)
            joined[-overlap:] = joined[-overlap:] * (1.0 - mix) + sustain[:overlap] * mix
        joined = np.concatenate((joined, sustain[overlap:sustain_length]))
        fade = min(int(round(0.035 * sample_rate)), len(joined) // 4)
        if fade:
            joined[-fade:] *= np.cos(np.linspace(0.0, math.pi / 2.0, fade)) ** 2
        pieces.extend((joined, gap))
    audition_path = output.parent / filename
    write_pcm24(audition_path, np.concatenate(pieces), sample_rate)
    return audition_path
    (output / "LICENSE").write_text(
        f"{license_name}\n\nDo not redistribute this evaluation voice bank until its source terms are verified.\n",
        encoding="utf-8",
    )


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--version", default="1.2.3-world-evaluation")
    parser.add_argument("--license", default="Private evaluation")
    parser.add_argument("--sustain-seconds", type=float, default=1.6)
    parser.add_argument("--spectral-motion", type=float, default=0.08)
    parser.add_argument(
        "--formant-follow",
        type=float,
        default=0.65,
        help="fraction of zone distance from E4 followed by the formants",
    )
    parser.add_argument("--frame-period-ms", type=float, default=5.0)
    args = parser.parse_args()

    if args.sustain_seconds < 0.5:
        raise ValueError("Sustain must be at least 0.5 seconds")
    spectral_motion = float(np.clip(args.spectral_motion, 0.0, 1.0))
    formant_follow = float(np.clip(args.formant_follow, 0.0, 1.0))
    analyses: dict[str, Analysis] = {}
    sample_rate: int | None = None
    for token in TOKENS:
        path = args.source / f"{token}.wav"
        if not path.is_file():
            raise ValueError(f"Missing source token: {path}")
        analysis = analyze(path, args.frame_period_ms)
        if sample_rate is None:
            sample_rate = analysis.sample_rate
        elif analysis.sample_rate != sample_rate:
            raise ValueError("All source WAVs must have the same sample rate")
        analyses[token] = analysis
        voiced_f0 = analysis.f0[analysis.sustain_start:analysis.sustain_end]
        print(
            f"{token:>3}: {analysis.active_start / analysis.sample_rate:5.3f}-"
            f"{analysis.active_end / analysis.sample_rate:5.3f} s, "
            f"sustain {analysis.time_axis[analysis.sustain_start]:5.3f}-"
            f"{analysis.time_axis[analysis.sustain_end - 1]:5.3f} s, "
            f"source {float(np.median(voiced_f0)):6.1f} Hz"
        )

    assert sample_rate is not None
    samples_dir = args.output / "samples"
    samples_dir.mkdir(parents=True, exist_ok=True)
    for token in TOKENS:
        for root in ZONE_ROOTS:
            attack, sustain = render_zone(
                token,
                analyses[token],
                analyses[SUSTAIN_REFERENCE.get(token, token)],
                root,
                args.sustain_seconds,
                spectral_motion,
                formant_follow,
                analyses,
            )
            stem = f"{token}-m{root}"
            write_pcm24(samples_dir / f"{stem}-attack.wav", attack, sample_rate)
            write_pcm24(samples_dir / f"{stem}-sustain.wav", sustain, sample_rate)
        print(f"{token:>3}: rendered {len(ZONE_ROOTS)} exact-pitch zones")

    manifest = make_manifest(sample_rate, args.sustain_seconds, args.version, args.license)
    (args.output / "manifest.json").write_text(
        json.dumps(manifest, indent=2) + "\n", encoding="utf-8"
    )
    write_metadata(args.output, args.license)
    audition_path = write_e4_audition(args.output, sample_rate)
    print(args.output)
    print(audition_path)


if __name__ == "__main__":
    main()
