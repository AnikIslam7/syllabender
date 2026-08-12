#include "core/OnsetDetector.h"

#include <algorithm>
#include <cmath>

namespace syllabender {

void OnsetDetector::prepare(double sampleRate) {
  mSampleRate = std::max(8000.0, sampleRate);
  mAttackCoeff = std::exp(-1.0 / (0.0025 * mSampleRate));
  mReleaseCoeff = std::exp(-1.0 / (0.025 * mSampleRate));
  reset();
}

void OnsetDetector::reset() {
  mEnvelope = 0.0;
  mSlowEnvelope = 0.0;
  mRepickBaseline = 1.0;
  mRefractorySamples = 0;
  mHasTriggered = false;
  mActive = false;
  mOverload = false;
}

bool OnsetDetector::process(double sample, double sensitivity, double gateDb) {
  const double absolute = std::abs(sample);
  const double coefficient = absolute > mEnvelope ? mAttackCoeff : mReleaseCoeff;
  mEnvelope = coefficient * mEnvelope + (1.0 - coefficient) * absolute;
  mSlowEnvelope += (mEnvelope - mSlowEnvelope) * (1.0 - std::exp(-1.0 / (0.035 * mSampleRate)));

  const double gate = std::pow(10.0, std::clamp(gateDb, -90.0, 0.0) / 20.0);
  const double hysteresis = gate * 0.65;
  mActive = mActive ? mEnvelope >= hysteresis : mEnvelope >= gate;
  mOverload = absolute >= 0.98;
  const double envelopeRatio = mEnvelope / (mSlowEnvelope + 1.0e-8);

  if (mRefractorySamples > 0) {
    --mRefractorySamples;
    mRepickBaseline = envelopeRatio;
    return false;
  }

  const double normalizedSensitivity = std::clamp(sensitivity, 0.0, 1.0);
  if (mHasTriggered) {
    // Follow falling ratios immediately, but let the baseline rise only slowly.
    // A pick rises much faster than this; gradual harmonic/dynamic changes do not.
    mRepickBaseline = std::min(envelopeRatio, mRepickBaseline + 3.0 / mSampleRate);
  }

  // The first pick uses a conservative absolute fast/slow ratio. For repicks,
  // detect a fresh rise above the post-attack valley instead: this works while
  // the previous string is still loud and does not require it to decay first.
  const double initialThreshold = 1.15 + (1.0 - normalizedSensitivity) * 1.8;
  const double repickRise = 0.16 + (1.0 - normalizedSensitivity) * 0.06;
  const bool transient = mEnvelope > gate && (mHasTriggered
    ? envelopeRatio >= mRepickBaseline + repickRise
    : envelopeRatio > initialThreshold);
  if (transient) {
    mRefractorySamples = static_cast<int>(0.035 * mSampleRate);
    mHasTriggered = true;
    mRepickBaseline = envelopeRatio;
    return true;
  }
  return false;
}

} // namespace syllabender
