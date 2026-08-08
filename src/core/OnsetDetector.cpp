#include "core/OnsetDetector.h"

#include <algorithm>
#include <cmath>

namespace syllabender {

void OnsetDetector::prepare(double sampleRate) {
  mSampleRate = std::max(8000.0, sampleRate);
  mAttackCoeff = std::exp(-1.0 / (0.0025 * mSampleRate));
  mReleaseCoeff = std::exp(-1.0 / (0.070 * mSampleRate));
  reset();
}

void OnsetDetector::reset() {
  mEnvelope = 0.0;
  mSlowEnvelope = 0.0;
  mRefractorySamples = 0;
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

  if (mRefractorySamples > 0) {
    --mRefractorySamples;
    return false;
  }

  const double normalizedSensitivity = std::clamp(sensitivity, 0.0, 1.0);
  const double ratioThreshold = 1.15 + (1.0 - normalizedSensitivity) * 1.8;
  const bool transient = mEnvelope > gate && mEnvelope > (mSlowEnvelope + 1.0e-8) * ratioThreshold;
  if (transient) {
    mRefractorySamples = static_cast<int>(0.050 * mSampleRate);
    return true;
  }
  return false;
}

} // namespace syllabender

