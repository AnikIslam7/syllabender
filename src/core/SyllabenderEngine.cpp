#include "core/SyllabenderEngine.h"

#include <algorithm>
#include <cmath>

namespace syllabender {

void SyllabenderEngine::prepare(double sampleRate, int) {
  mSampleRate = std::max(8000.0, sampleRate);
  mOnset.prepare(mSampleRate);
  mPitch.prepare(mSampleRate);
  mVoice.prepare(mSampleRate);
  mSampleVoice.prepare(mSampleRate);
  reset();
}

void SyllabenderEngine::reset() {
  mOnset.reset();
  mPitch.reset();
  mVoice.reset();
  mSampleVoice.reset();
  mSampleVoice.setPack(mVoicePack);
  mSequencer.reset();
  mLastPitchHz = 0.0;
  mConfidence = 0.0;
  mPendingOnsetSamples = 0;
  mSamplesSinceReliablePitch = 0;
  mConfirmedPitchFrames = 0;
  mCandidatePitchHz = 0.0;
  mAcceptedPitchHz = 0.0;
  mJumpCandidatePitchHz = 0.0;
  mJumpCandidateFrames = 0;
  mSamplesSincePickedOnset = -1;
  mPendingOnset = false;
  mVoiceActive = false;
  mSnapshotVoiceFrequency.store(0.0, std::memory_order_relaxed);
}

PhraseSequencer::ParseResult SyllabenderEngine::setPhrase(std::string_view phrase) { return mSequencer.setPhrase(phrase); }
void SyllabenderEngine::setRandomSeed(std::uint32_t seed) { mSequencer.setSeed(seed); }
void SyllabenderEngine::setVoicePack(const VoicePack* pack) {
  mVoicePack = pack;
  mSampleVoice.setPack(mVoicePack);
  if (pack)
    mSequencer.setGroups(pack->scatGroup, pack->randomGroup);
  else
    mSequencer.setGroups({}, {});
  mUsingSampleVoice = false;
}
void SyllabenderEngine::clearVoicePack() {
  mVoicePack = nullptr;
  mSampleVoice.setPack(nullptr);
  mSequencer.setGroups({}, {});
  mUsingSampleVoice = false;
}
void SyllabenderEngine::resetSequence() { mSequencer.reset(); }

double SyllabenderEngine::snapFrequency(double frequencyHz) {
  const double midi = 69.0 + 12.0 * std::log2(frequencyHz / 440.0);
  return 440.0 * std::pow(2.0, (std::round(midi) - 69.0) / 12.0);
}

void SyllabenderEngine::triggerVoice(double trackedPitch, double velocity,
                                     const EngineParameters& parameters) {
  const Token token = mSequencer.trigger(parameters.voiceMode);
  mUsingSampleVoice = mSampleVoice.hasToken(token);
  if (mUsingSampleVoice)
    mSampleVoice.noteOn(token, trackedPitch, velocity);
  else
    mVoice.noteOn(token, trackedPitch, velocity);
  mSnapshotToken.store(static_cast<int>(token), std::memory_order_relaxed);
  mSnapshotVoiceFrequency.store(trackedPitch, std::memory_order_relaxed);
  mVoiceActive = true;
}

double SyllabenderEngine::stabilizeActivePitch(double frequencyHz, bool recentPickedOnset) {
  if (mAcceptedPitchHz <= 0.0) {
    mAcceptedPitchHz = frequencyHz;
    return frequencyHz;
  }

  double candidate = frequencyHz;
  const double rawCents = 1200.0 * std::log2(candidate / mAcceptedPitchHz);
  const double nearestOctave = std::round(rawCents / 1200.0);
  const double octaveError = std::abs(rawCents - nearestOctave * 1200.0);
  // A guitar does not jump an octave within one 2 ms tracker hop. Correct the
  // classic harmonic/subharmonic error while preserving picked octave changes,
  // which arrive through the separate onset path below.
  if (!recentPickedOnset && nearestOctave != 0.0 && octaveError < 110.0)
    candidate *= std::pow(2.0, -nearestOctave);

  const double distance = std::abs(1200.0 * std::log2(candidate / mAcceptedPitchHz));
  if (distance <= 260.0) {
    mAcceptedPitchHz = candidate;
    mJumpCandidatePitchHz = 0.0;
    mJumpCandidateFrames = 0;
    return mAcceptedPitchHz;
  }

  const double jumpSeparation = mJumpCandidatePitchHz > 0.0
    ? std::abs(1200.0 * std::log2(candidate / mJumpCandidatePitchHz)) : 0.0;
  if (mJumpCandidatePitchHz <= 0.0 || jumpSeparation > 70.0) {
    mJumpCandidatePitchHz = candidate;
    mJumpCandidateFrames = 1;
  } else if (++mJumpCandidateFrames >= (recentPickedOnset ? 2 : 4)) {
    mAcceptedPitchHz = candidate;
    mJumpCandidatePitchHz = 0.0;
    mJumpCandidateFrames = 0;
  }
  return mAcceptedPitchHz;
}

void SyllabenderEngine::process(const double* const* inputs, double* const* outputs, int inputChannels,
                                int outputChannels, int frameCount, const EngineParameters& parameters) {
  const double directGain = std::clamp(parameters.directLevel, 0.0, 1.0);
  const double voiceGain = dbToGain(parameters.voiceLevelDb);
  const double outputGain = dbToGain(parameters.outputLevelDb);

  for (int frame = 0; frame < frameCount; ++frame) {
    double mono = 0.0;
    for (int channel = 0; channel < inputChannels; ++channel)
      mono += inputs[channel][frame];
    if (inputChannels > 0)
      mono /= static_cast<double>(inputChannels);

    const bool onset = mOnset.process(mono, parameters.sensitivity, parameters.gateDb);
    if (onset) {
      if (mVoiceActive && mAcceptedPitchHz > 0.0) {
        // A connected pick is a syllable boundary, not a reason to cold-start
        // pitch tracking. Retrigger immediately at the last reliable pitch,
        // then let the continuously running tracker settle onto the new note.
        const double trackedPitch = parameters.pitchMode == PitchMode::Snap
          ? snapFrequency(mAcceptedPitchHz) : mAcceptedPitchHz;
        triggerVoice(trackedPitch, mOnset.envelope(), parameters);
        mPendingOnset = false;
        mPendingOnsetSamples = 0;
        mConfirmedPitchFrames = 0;
        mCandidatePitchHz = 0.0;
        mJumpCandidatePitchHz = 0.0;
        mJumpCandidateFrames = 0;
        mSamplesSincePickedOnset = 0;
        mSamplesSinceReliablePitch = 0;
      } else {
        // The first note has no usable previous pitch. Its analysis must begin
        // after the pick so the transient and preceding silence cannot win.
        mPitch.reset();
        mLastPitchHz = 0.0;
        mConfidence = 0.0;
        mPendingOnset = true;
        mPendingOnsetSamples = 0;
        mConfirmedPitchFrames = 0;
        mCandidatePitchHz = 0.0;
        mSamplesSincePickedOnset = -1;
      }
    } else if (mPendingOnset && ++mPendingOnsetSamples > static_cast<int>(0.120 * mSampleRate)) {
      mPendingOnset = false;
    }

    if (mSamplesSincePickedOnset >= 0) {
      ++mSamplesSincePickedOnset;
      if (mSamplesSincePickedOnset > static_cast<int>(0.080 * mSampleRate))
        mSamplesSincePickedOnset = -1;
    }

    const auto pitch = mPitch.process(mono);
    if (pitch.updated) {
      mLastPitchHz = pitch.frequencyHz;
      mConfidence = pitch.confidence;
    }

    const double requiredConfidence = 0.62 + (1.0 - std::clamp(parameters.sensitivity, 0.0, 1.0)) * 0.16;
    const bool pitchInRange = mLastPitchHz >= kMinPitchHz && mLastPitchHz <= kMaxPitchHz;
    const bool pitchValid = mOnset.active() && pitchInRange && mConfidence >= requiredConfidence;
    const bool sustainPitchValid = pitchInRange && mConfidence >= std::max(0.55, requiredConfidence - 0.15);
    if (mPendingOnset && pitch.updated) {
      const bool onsetPitchValid = pitchValid && mConfidence >= std::max(0.78, requiredConfidence);
      const double separationCents = onsetPitchValid && mCandidatePitchHz > 0.0
        ? std::abs(1200.0 * std::log2(mLastPitchHz / mCandidatePitchHz)) : 0.0;
      if (!onsetPitchValid) {
        mConfirmedPitchFrames = 0;
        mCandidatePitchHz = 0.0;
      } else if (mCandidatePitchHz <= 0.0 || separationCents > 70.0) {
        mCandidatePitchHz = mLastPitchHz;
        mConfirmedPitchFrames = 1;
      } else {
        mCandidatePitchHz += (mLastPitchHz - mCandidatePitchHz) * 0.35;
        mConfirmedPitchFrames = std::min(mConfirmedPitchFrames + 1, 2);
      }
    }
    if (mPendingOnset && pitchValid && mConfirmedPitchFrames >= 2) {
      mAcceptedPitchHz = mCandidatePitchHz;
      mJumpCandidatePitchHz = 0.0;
      mJumpCandidateFrames = 0;
      const double trackedPitch = parameters.pitchMode == PitchMode::Snap
        ? snapFrequency(mAcceptedPitchHz) : mAcceptedPitchHz;
      triggerVoice(trackedPitch, mOnset.envelope(), parameters);
      mPendingOnset = false;
      mConfirmedPitchFrames = 0;
      mCandidatePitchHz = 0.0;
      mSamplesSinceReliablePitch = 0;
    } else if (mVoiceActive) {
      if (pitch.updated && sustainPitchValid) {
        mSamplesSinceReliablePitch = 0;
        const bool holdingPickTransient = mSamplesSincePickedOnset >= 0 &&
          mSamplesSincePickedOnset < static_cast<int>(0.006 * mSampleRate);
        if (!holdingPickTransient) {
          const bool recentPickedOnset = mSamplesSincePickedOnset >= 0;
          const double stablePitch = stabilizeActivePitch(mLastPitchHz, recentPickedOnset);
          const double trackedPitch = parameters.pitchMode == PitchMode::Snap
            ? snapFrequency(stablePitch) : stablePitch;
          if (mUsingSampleVoice)
            mSampleVoice.setTargetFrequency(trackedPitch, recentPickedOnset);
          else
            mVoice.setTargetFrequency(trackedPitch, recentPickedOnset);
          mSnapshotVoiceFrequency.store(trackedPitch, std::memory_order_relaxed);
        }
      } else {
        mSamplesSinceReliablePitch = std::min(mSamplesSinceReliablePitch + 1,
                                              static_cast<int>(mSampleRate));
      }

      if (!mOnset.active() && mSamplesSinceReliablePitch > static_cast<int>(0.060 * mSampleRate)) {
        mVoice.noteOff();
        mSampleVoice.noteOff();
        mVoiceActive = false;
        mAcceptedPitchHz = 0.0;
        mJumpCandidatePitchHz = 0.0;
        mJumpCandidateFrames = 0;
      }
    }

    const double vocal = mUsingSampleVoice ? mSampleVoice.process(parameters) : mVoice.process(parameters);
    for (int channel = 0; channel < outputChannels; ++channel) {
      const double direct = inputChannels > 0 ? inputs[std::min(channel, inputChannels - 1)][frame] : 0.0;
      outputs[channel][frame] = (direct * directGain + vocal * voiceGain) * outputGain;
    }
  }

  const double displayPitchHz = mVoiceActive && mAcceptedPitchHz > 0.0 ? mAcceptedPitchHz : mLastPitchHz;
  const double nearestMidi = displayPitchHz > 0.0 ? std::round(69.0 + 12.0 * std::log2(displayPitchHz / 440.0)) : 0.0;
  const double reference = 440.0 * std::pow(2.0, (nearestMidi - 69.0) / 12.0);
  const double cents = displayPitchHz > 0.0 ? 1200.0 * std::log2(displayPitchHz / reference) : 0.0;
  mSnapshotFrequency.store(displayPitchHz, std::memory_order_relaxed);
  mSnapshotConfidence.store(mConfidence, std::memory_order_relaxed);
  mSnapshotLevel.store(mOnset.envelope(), std::memory_order_relaxed);
  mSnapshotCents.store(cents, std::memory_order_relaxed);
  mSnapshotVoiced.store(mVoiceActive, std::memory_order_relaxed);
  mSnapshotOverload.store(mOnset.overload(), std::memory_order_relaxed);
}

TrackingSnapshot SyllabenderEngine::snapshot() const {
  TrackingSnapshot result;
  result.frequencyHz = mSnapshotFrequency.load(std::memory_order_relaxed);
  result.voiceFrequencyHz = mSnapshotVoiceFrequency.load(std::memory_order_relaxed);
  result.confidence = mSnapshotConfidence.load(std::memory_order_relaxed);
  result.inputLevel = mSnapshotLevel.load(std::memory_order_relaxed);
  result.cents = mSnapshotCents.load(std::memory_order_relaxed);
  result.voiced = mSnapshotVoiced.load(std::memory_order_relaxed);
  result.overload = mSnapshotOverload.load(std::memory_order_relaxed);
  result.token = static_cast<Token>(mSnapshotToken.load(std::memory_order_relaxed));
  return result;
}

} // namespace syllabender
