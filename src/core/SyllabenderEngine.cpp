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
  mDropoutSamples = 0;
  mPendingOnsetSamples = 0;
  mConfirmedPitchFrames = 0;
  mCandidatePitchHz = 0.0;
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
      mPendingOnset = true;
      mPendingOnsetSamples = 0;
      mConfirmedPitchFrames = 0;
      mCandidatePitchHz = 0.0;
    } else if (mPendingOnset && ++mPendingOnsetSamples > static_cast<int>(0.120 * mSampleRate)) {
      mPendingOnset = false;
    }

    const auto pitch = mPitch.process(mono);
    if (pitch.updated) {
      mLastPitchHz = pitch.frequencyHz;
      mConfidence = pitch.confidence;
    }

    const double requiredConfidence = 0.62 + (1.0 - std::clamp(parameters.sensitivity, 0.0, 1.0)) * 0.16;
    const bool pitchValid = mOnset.active() && mLastPitchHz >= kMinPitchHz && mLastPitchHz <= kMaxPitchHz &&
                            mConfidence >= requiredConfidence;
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
    const double trackedPitch = parameters.pitchMode == PitchMode::Snap ? snapFrequency(mLastPitchHz) : mLastPitchHz;

    if (mPendingOnset && pitchValid && mConfirmedPitchFrames >= 2) {
      const Token token = mSequencer.trigger(parameters.voiceMode);
      mUsingSampleVoice = mSampleVoice.hasToken(token);
      if (mUsingSampleVoice)
        mSampleVoice.noteOn(token, trackedPitch, mOnset.envelope());
      else
        mVoice.noteOn(token, trackedPitch, mOnset.envelope());
      mSnapshotToken.store(static_cast<int>(token), std::memory_order_relaxed);
      mSnapshotVoiceFrequency.store(trackedPitch, std::memory_order_relaxed);
      mPendingOnset = false;
      mConfirmedPitchFrames = 0;
      mCandidatePitchHz = 0.0;
      mDropoutSamples = 0;
      mVoiceActive = true;
    } else if (mVoiceActive) {
      if (pitchValid) {
        mDropoutSamples = 0;
        if (mUsingSampleVoice)
          mSampleVoice.setTargetFrequency(trackedPitch);
        else
          mVoice.setTargetFrequency(trackedPitch);
        mSnapshotVoiceFrequency.store(trackedPitch, std::memory_order_relaxed);
      } else if (++mDropoutSamples > static_cast<int>(0.300 * mSampleRate)) {
        mVoice.noteOff();
        mSampleVoice.noteOff();
        mVoiceActive = false;
      }
    }

    const double vocal = mUsingSampleVoice ? mSampleVoice.process(parameters) : mVoice.process(parameters);
    for (int channel = 0; channel < outputChannels; ++channel) {
      const double direct = inputChannels > 0 ? inputs[std::min(channel, inputChannels - 1)][frame] : 0.0;
      outputs[channel][frame] = (direct * directGain + vocal * voiceGain) * outputGain;
    }
  }

  const double nearestMidi = mLastPitchHz > 0.0 ? std::round(69.0 + 12.0 * std::log2(mLastPitchHz / 440.0)) : 0.0;
  const double reference = 440.0 * std::pow(2.0, (nearestMidi - 69.0) / 12.0);
  const double cents = mLastPitchHz > 0.0 ? 1200.0 * std::log2(mLastPitchHz / reference) : 0.0;
  mSnapshotFrequency.store(mLastPitchHz, std::memory_order_relaxed);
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
