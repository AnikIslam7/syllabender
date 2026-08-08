#include "core/PitchTracker.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace syllabender {

void PitchTracker::prepare(double sampleRate) {
  mInputRate = std::max(kAnalysisRate, sampleRate);
  mLowpassCoefficient = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * 1800.0 / mInputRate);
  reset();
}

void PitchTracker::reset() {
  mRateAccumulator = 0.0;
  mLowpassState = 0.0;
  mRing.fill(0.0);
  mChronological.fill(0.0);
  mDifference.fill(0.0);
  mCmnd.fill(1.0);
  mWriteIndex = 0;
  mAvailable = 0;
  // Analyse immediately when the first full causal window becomes available;
  // subsequent analyses use the normal hop interval.
  mSinceAnalysis = kHopSize;
}

PitchTracker::Result PitchTracker::process(double sample) {
  mLowpassState += mLowpassCoefficient * (sample - mLowpassState);
  mRateAccumulator += kAnalysisRate;
  if (mRateAccumulator < mInputRate)
    return {};

  mRateAccumulator -= mInputRate;
  mRing[mWriteIndex] = mLowpassState;
  mWriteIndex = (mWriteIndex + 1) % kWindowSize;
  mAvailable = std::min(mAvailable + 1, kWindowSize);

  if (mAvailable < kWindowSize || ++mSinceAnalysis < kHopSize)
    return {};

  mSinceAnalysis = 0;
  return analyse();
}

PitchTracker::Result PitchTracker::analyse() {
  for (std::size_t index = 0; index < kWindowSize; ++index)
    mChronological[index] = mRing[(mWriteIndex + index) % kWindowSize];

  const std::size_t minimumTau = static_cast<std::size_t>(std::floor(kAnalysisRate / kMaxPitchHz));
  const std::size_t maximumTau = std::min(kMaxTau, static_cast<std::size_t>(std::ceil(kAnalysisRate / kMinPitchHz)));

  mDifference.fill(0.0);
  for (std::size_t tau = 1; tau <= maximumTau; ++tau) {
    double sum = 0.0;
    for (std::size_t index = 0; index + tau < kWindowSize; ++index) {
      const double delta = mChronological[index] - mChronological[index + tau];
      sum += delta * delta;
    }
    mDifference[tau] = sum;
  }

  mCmnd[0] = 1.0;
  double running = 0.0;
  for (std::size_t tau = 1; tau <= maximumTau; ++tau) {
    running += mDifference[tau];
    mCmnd[tau] = running > 1.0e-16 ? mDifference[tau] * static_cast<double>(tau) / running : 1.0;
  }

  std::size_t selected = 0;
  constexpr double threshold = 0.16;
  for (std::size_t tau = minimumTau; tau <= maximumTau; ++tau) {
    if (mCmnd[tau] < threshold) {
      while (tau + 1 <= maximumTau && mCmnd[tau + 1] < mCmnd[tau])
        ++tau;
      selected = tau;
      break;
    }
  }

  if (selected == 0) {
    double best = std::numeric_limits<double>::max();
    for (std::size_t tau = minimumTau; tau <= maximumTau; ++tau) {
      if (mCmnd[tau] < best) {
        best = mCmnd[tau];
        selected = tau;
      }
    }
  }

  if (selected == 0)
    return {0.0, 0.0, true};

  double refinedTau = static_cast<double>(selected);
  if (selected > minimumTau && selected < maximumTau) {
    const double left = mCmnd[selected - 1];
    const double center = mCmnd[selected];
    const double right = mCmnd[selected + 1];
    const double denominator = left - 2.0 * center + right;
    if (std::abs(denominator) > 1.0e-12)
      refinedTau += 0.5 * (left - right) / denominator;
  }

  const double frequency = kAnalysisRate / refinedTau;
  const double confidence = std::clamp(1.0 - mCmnd[selected], 0.0, 1.0);
  if (frequency < kMinPitchHz * 0.98 || frequency > kMaxPitchHz * 1.02)
    return {0.0, 0.0, true};
  return {std::clamp(frequency, kMinPitchHz, kMaxPitchHz), confidence, true};
}

} // namespace syllabender
