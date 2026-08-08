#pragma once

#include "core/Types.h"

#include <array>
#include <cstddef>

namespace syllabender {

class PitchTracker {
public:
  struct Result {
    double frequencyHz = 0.0;
    double confidence = 0.0;
    bool updated = false;
  };

  void prepare(double sampleRate);
  void reset();
  Result process(double sample);

private:
  static constexpr double kAnalysisRate = 12000.0;
  static constexpr std::size_t kWindowSize = 512;
  static constexpr std::size_t kHopSize = 32;
  static constexpr std::size_t kMaxTau = 160;

  Result analyse();

  double mInputRate = 48000.0;
  double mRateAccumulator = 0.0;
  double mLowpassState = 0.0;
  double mLowpassCoefficient = 0.0;
  std::array<double, kWindowSize> mRing{};
  std::array<double, kWindowSize> mChronological{};
  std::array<double, kMaxTau + 1> mDifference{};
  std::array<double, kMaxTau + 1> mCmnd{};
  std::size_t mWriteIndex = 0;
  std::size_t mAvailable = 0;
  std::size_t mSinceAnalysis = 0;
};

} // namespace syllabender

