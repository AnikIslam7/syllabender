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
  mSample = mPack->sample(token);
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

double SampleVoice::readLinear(const std::vector<float>& samples, double position) {
  if (samples.empty())
    return 0.0;
  const auto first = static_cast<std::size_t>(std::max(0.0, std::floor(position)));
  const auto second = std::min(first + 1, samples.size() - 1);
  const double fraction = position - std::floor(position);
  return samples[std::min(first, samples.size() - 1)] * (1.0 - fraction) + samples[second] * fraction;
}

double SampleVoice::process(const EngineParameters& parameters) {
  if (!mSample)
    return 0.0;
  const double attack = std::max(0.0005, parameters.attackMs * 0.001);
  const double release = std::max(0.005, parameters.releaseMs * 0.001);
  const double coefficient = 1.0 - std::exp(-1.0 / ((mGate ? attack : release) * mOutputRate));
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
    value = readLinear(mSample->attack, mPosition);
    mPosition += ratio;
    if (mPosition >= mSample->attack.size()) {
      mPlayingAttack = false;
      mPosition = 0.0;
    }
  } else {
    value = readLinear(mSample->sustain, mPosition);
    const double loopStart = static_cast<double>(mSample->loopStart);
    const double loopEnd = static_cast<double>(mSample->loopEnd);
    const double loopLength = loopEnd - loopStart;
    const double crossfadeLength = std::min(256.0, loopLength * 0.25);
    if (crossfadeLength > 1.0 && mPosition >= loopEnd - crossfadeLength) {
      const double mix = std::clamp((mPosition - (loopEnd - crossfadeLength)) / crossfadeLength, 0.0, 1.0);
      const double wrappedPosition = loopStart + (mPosition - (loopEnd - crossfadeLength));
      value = value * (1.0 - mix) + readLinear(mSample->sustain, wrappedPosition) * mix;
    }
    mPosition += ratio;
    if (mPosition >= loopEnd)
      mPosition = loopStart + std::fmod(mPosition - loopStart, std::max(1.0, loopLength));
  }
  return value * dbToGain(mSample->gainDb) * mEnvelope * mVelocity;
}

} // namespace syllabender
