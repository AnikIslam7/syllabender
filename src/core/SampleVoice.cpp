#include "core/SampleVoice.h"

#include <algorithm>
#include <cmath>

namespace syllabender {

void SampleVoice::prepare(double sampleRate) {
  mOutputRate = std::max(8000.0, sampleRate);
  reset();
}

void SampleVoice::reset() {
  mSample = nullptr;
  mFrequency = 220.0;
  mTargetFrequency = 220.0;
  mPosition = 0.0;
  mEnvelope = 0.0;
  mVelocity = 1.0;
  mPlayingAttack = false;
  mGate = false;
}

void SampleVoice::setPack(const VoicePack* pack) {
  reset();
  mPack = pack;
}

bool SampleVoice::hasToken(Token token) const { return mPack && mPack->sample(token); }

void SampleVoice::noteOn(Token token, double frequencyHz, double velocity) {
  if (!mPack)
    return;
  mSample = mPack->sample(token, frequencyHz);
  if (!mSample)
    return;
  mFrequency = mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
  mPosition = 0.0;
  mVelocity = std::clamp(velocity * 5.0, 0.2, 1.0);
  mPlayingAttack = !mSample->attack.empty();
  mGate = true;
}

void SampleVoice::noteOff() { mGate = false; }

void SampleVoice::setTargetFrequency(double frequencyHz) {
  mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
}

double SampleVoice::readCubic(const std::vector<float>& samples, double position) {
  if (samples.empty())
    return 0.0;
  const double bounded = std::clamp(position, 0.0, static_cast<double>(samples.size() - 1));
  const auto index = static_cast<std::size_t>(std::floor(bounded));
  const double fraction = bounded - std::floor(bounded);
  const double y0 = samples[index > 0 ? index - 1 : index];
  const double y1 = samples[index];
  const double y2 = samples[std::min(index + 1, samples.size() - 1)];
  const double y3 = samples[std::min(index + 2, samples.size() - 1)];
  const double a0 = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
  const double a1 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
  const double a2 = -0.5 * y0 + 0.5 * y2;
  return ((a0 * fraction + a1) * fraction + a2) * fraction + y1;
}

double SampleVoice::process(const EngineParameters& parameters) {
  if (!mSample)
    return 0.0;
  const double attack = std::max(0.0005, parameters.attackMs * 0.001);
  const double release = std::max(0.005, parameters.releaseMs * 0.001);
  // Attack and release controls describe the time to settle within 60 dB,
  // rather than an RC time constant that would ring for many times the label.
  constexpr double kSettle60dB = 6.907755278982137;
  const double coefficient = 1.0 - std::exp(-kSettle60dB / ((mGate ? attack : release) * mOutputRate));
  mEnvelope += ((mGate ? 1.0 : 0.0) - mEnvelope) * coefficient;
  if (mEnvelope < 1.0e-8 && !mGate)
    return 0.0;

  const double glide = std::max(0.0001, parameters.glideMs * 0.001);
  mFrequency += (mTargetFrequency - mFrequency) * (1.0 - std::exp(-1.0 / (glide * mOutputRate)));
  const double targetMidi = 69.0 + 12.0 * std::log2(mFrequency / 440.0);
  const double ratio = std::pow(2.0, (targetMidi - mSample->rootMidi) / 12.0)
    * static_cast<double>(mSample->sampleRate) / mOutputRate;

  double value = 0.0;
  if (mPlayingAttack) {
    value = readCubic(mSample->attack, mPosition);
    const double crossfadeLength = std::min(mSample->sampleRate * 0.030,
                                            static_cast<double>(mSample->attack.size()) * 0.25);
    const double crossfadeStart = static_cast<double>(mSample->attack.size()) - crossfadeLength;
    if (crossfadeLength > 1.0 && mPosition >= crossfadeStart) {
      const double sustainPosition = mPosition - crossfadeStart;
      const double mix = std::clamp(sustainPosition / crossfadeLength, 0.0, 1.0);
      value = value * (1.0 - mix) + readCubic(mSample->sustain, sustainPosition) * mix;
    }
    mPosition += ratio;
    if (mPosition >= mSample->attack.size()) {
      mPlayingAttack = false;
      mPosition = std::max(0.0, mPosition - crossfadeStart);
    }
  } else {
    value = readCubic(mSample->sustain, mPosition);
    const double loopStart = static_cast<double>(mSample->loopStart);
    const double loopEnd = static_cast<double>(mSample->loopEnd);
    const double loopLength = loopEnd - loopStart;
    const double crossfadeLength = std::min(mSample->sampleRate * 0.030, loopLength * 0.25);
    if (crossfadeLength > 1.0 && mPosition >= loopEnd - crossfadeLength) {
      const double mix = std::clamp((mPosition - (loopEnd - crossfadeLength)) / crossfadeLength, 0.0, 1.0);
      const double wrappedPosition = loopStart + (mPosition - (loopEnd - crossfadeLength));
      value = value * (1.0 - mix) + readCubic(mSample->sustain, wrappedPosition) * mix;
    }
    mPosition += ratio;
    if (mPosition >= loopEnd)
      mPosition = loopStart + std::fmod(mPosition - loopStart, std::max(1.0, loopLength));
  }
  return value * dbToGain(mSample->gainDb) * mEnvelope * mVelocity;
}

} // namespace syllabender
