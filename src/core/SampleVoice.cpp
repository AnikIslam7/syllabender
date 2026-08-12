#include "core/SampleVoice.h"

#include <algorithm>
#include <cmath>

namespace syllabender {

void SampleVoice::prepare(double sampleRate) {
  mOutputRate = std::max(8000.0, sampleRate);
  reset();
}

void SampleVoice::reset() {
  mLower = {};
  mUpper = {};
  mUpperMix = 0.0;
  mFadingLower = {};
  mFadingUpper = {};
  mFadingUpperMix = 0.0;
  mFadingFrequency = 220.0;
  mFadingVelocity = 1.0;
  mCrossfadeSamplesRemaining = 0;
  mCrossfadeSamplesTotal = 0;
  mFrequency = 220.0;
  mTargetFrequency = 220.0;
  mEnvelope = 0.0;
  mVelocity = 1.0;
  mGate = false;
  mToken = Token::Ah;
}

void SampleVoice::setPack(const VoicePack* pack) {
  reset();
  mPack = pack;
}

bool SampleVoice::hasToken(Token token) const { return mPack && mPack->sample(token); }

double SampleVoice::maximumAttackSeconds(Token token) {
  switch (token) {
    case Token::Ah:
    case Token::Eh:
    case Token::Ee:
    case Token::Oh:
    case Token::Oo:
      return 0.012;
    case Token::Pa:
      return 0.040;
    case Token::Nya:
    case Token::Ya:
      return 0.065;
    case Token::La:
    case Token::Li:
    case Token::Loo:
    case Token::Na:
    case Token::Ma:
      return 0.050;
    case Token::Invalid:
      return 0.012;
  }
  return 0.050;
}

void SampleVoice::beginVoiceTransition() {
  if (mLower.sample && mEnvelope > 1.0e-5) {
    mFadingLower = mLower;
    mFadingUpper = mUpper;
    mFadingUpperMix = mUpperMix;
    mFadingFrequency = mFrequency;
    mFadingVelocity = mVelocity;
    mCrossfadeSamplesTotal = std::max(1, static_cast<int>(std::round(0.008 * mOutputRate)));
    mCrossfadeSamplesRemaining = mCrossfadeSamplesTotal;
  } else {
    mFadingLower = {};
    mFadingUpper = {};
    mCrossfadeSamplesRemaining = 0;
    mCrossfadeSamplesTotal = 0;
  }
}

void SampleVoice::noteOn(Token token, double frequencyHz, double velocity) {
  if (!mPack)
    return;
  const auto blend = mPack->zoneBlend(token, frequencyHz);
  if (!blend.lower)
    return;

  beginVoiceTransition();

  const double maximumAttackFrames = maximumAttackSeconds(token) * blend.lower->sampleRate;
  const double lowerStart = static_cast<double>(blend.lower->attackStart);
  const double lowerEnd = std::min(static_cast<double>(blend.lower->attack.size()),
                                   lowerStart + maximumAttackFrames);
  mLower = {blend.lower, lowerStart, lowerEnd, lowerEnd > lowerStart + 1.0};
  if (blend.upper) {
    const double upperStart = static_cast<double>(blend.upper->attackStart);
    const double upperEnd = std::min(static_cast<double>(blend.upper->attack.size()),
                                     upperStart + maximumAttackSeconds(token) * blend.upper->sampleRate);
    mUpper = {blend.upper, upperStart, upperEnd, upperEnd > upperStart + 1.0};
  } else {
    mUpper = {};
  }
  mUpperMix = blend.upper ? blend.upperMix : 0.0;
  mFrequency = mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
  mVelocity = std::clamp(velocity * 5.0, 0.2, 1.0);
  mGate = true;
  mToken = token;
}

void SampleVoice::noteOff() { mGate = false; }

void SampleVoice::setTargetFrequency(double frequencyHz, bool immediate) {
  const double nextFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
  if (!mPack || !mLower.sample) {
    mTargetFrequency = nextFrequency;
    if (immediate)
      mFrequency = mTargetFrequency;
    return;
  }
  const auto blend = mPack->zoneBlend(mToken, nextFrequency);
  if (!blend.lower)
    return;
  if (blend.lower == mLower.sample && blend.upper == mUpper.sample) {
    mTargetFrequency = nextFrequency;
    if (immediate)
      mFrequency = mTargetFrequency;
    mUpperMix = blend.upper ? blend.upperMix : 0.0;
    return;
  }

  // Slides and picked jumps may cross a multisample boundary after note-on.
  // Move to the correct clean sustain zone without replaying another attack.
  beginVoiceTransition();
  mTargetFrequency = nextFrequency;
  if (immediate)
    mFrequency = mTargetFrequency;
  mLower = {blend.lower, static_cast<double>(blend.lower->loopStart),
            static_cast<double>(blend.lower->loopStart), false};
  if (blend.upper) {
    mUpper = {blend.upper, static_cast<double>(blend.upper->loopStart),
              static_cast<double>(blend.upper->loopStart), false};
  } else {
    mUpper = {};
  }
  mUpperMix = blend.upper ? blend.upperMix : 0.0;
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

double SampleVoice::processPlayback(PlaybackState& state, double targetMidi) {
  if (!state.sample)
    return 0.0;
  const VoiceSample& sample = *state.sample;
  const double ratio = std::pow(2.0, (targetMidi - sample.rootMidi) / 12.0)
    * static_cast<double>(sample.sampleRate) / mOutputRate;

  double value = 0.0;
  if (state.playingAttack) {
    value = readCubic(sample.attack, state.position);
    const double attackEnd = std::min(state.attackEnd, static_cast<double>(sample.attack.size()));
    const double attackLength = std::max(0.0, attackEnd - static_cast<double>(sample.attackStart));
    const double crossfadeLength = std::min(sample.sampleRate * 0.008, attackLength * 0.45);
    const double crossfadeStart = attackEnd - crossfadeLength;
    if (crossfadeLength > 1.0 && state.position >= crossfadeStart) {
      const double sustainPosition = state.position - crossfadeStart;
      const double mix = std::clamp(sustainPosition / crossfadeLength, 0.0, 1.0);
      value = value * (1.0 - mix) + readCubic(sample.sustain, sustainPosition) * mix;
    }
    state.position += ratio;
    if (state.position >= attackEnd) {
      state.playingAttack = false;
      state.position = std::max(0.0, state.position - crossfadeStart);
    }
  } else {
    value = readCubic(sample.sustain, state.position);
    const double loopStart = static_cast<double>(sample.loopStart);
    const double loopEnd = static_cast<double>(sample.loopEnd);
    const double loopLength = loopEnd - loopStart;
    const double crossfadeLength = std::min(sample.sampleRate * 0.030, loopLength * 0.25);
    if (crossfadeLength > 1.0 && state.position >= loopEnd - crossfadeLength) {
      const double mix = std::clamp((state.position - (loopEnd - crossfadeLength)) / crossfadeLength, 0.0, 1.0);
      const double wrappedPosition = loopStart + (state.position - (loopEnd - crossfadeLength));
      value = value * (1.0 - mix) + readCubic(sample.sustain, wrappedPosition) * mix;
    }
    state.position += ratio;
    if (state.position >= loopEnd)
      state.position = loopStart + std::fmod(state.position - loopStart, std::max(1.0, loopLength));
  }
  return value * dbToGain(sample.gainDb);
}

double SampleVoice::process(const EngineParameters& parameters) {
  if (!mLower.sample)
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
  const double lower = processPlayback(mLower, targetMidi);
  const double upper = processPlayback(mUpper, targetMidi);
  double voice = (lower * (1.0 - mUpperMix) + upper * mUpperMix) * mVelocity;

  if (mCrossfadeSamplesRemaining > 0 && mFadingLower.sample) {
    const double fadingMidi = 69.0 + 12.0 * std::log2(mFadingFrequency / 440.0);
    const double fadingLower = processPlayback(mFadingLower, fadingMidi);
    const double fadingUpper = processPlayback(mFadingUpper, fadingMidi);
    const double fadingVoice = (fadingLower * (1.0 - mFadingUpperMix) +
                                fadingUpper * mFadingUpperMix) * mFadingVelocity;
    const double progress = 1.0 - static_cast<double>(mCrossfadeSamplesRemaining) /
      static_cast<double>(std::max(1, mCrossfadeSamplesTotal));
    constexpr double kHalfPi = 1.57079632679489661923;
    voice = fadingVoice * std::cos(progress * kHalfPi) + voice * std::sin(progress * kHalfPi);
    if (--mCrossfadeSamplesRemaining == 0) {
      mFadingLower = {};
      mFadingUpper = {};
    }
  }

  return voice * mEnvelope;
}

} // namespace syllabender
