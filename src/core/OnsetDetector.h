#pragma once

namespace syllabender {

class OnsetDetector {
public:
  void prepare(double sampleRate);
  void reset();
  bool process(double sample, double sensitivity, double gateDb);

  double envelope() const { return mEnvelope; }
  bool active() const { return mActive; }
  bool overload() const { return mOverload; }

private:
  double mSampleRate = 48000.0;
  double mEnvelope = 0.0;
  double mSlowEnvelope = 0.0;
  double mAttackCoeff = 0.0;
  double mReleaseCoeff = 0.0;
  double mRepickBaseline = 1.0;
  int mRefractorySamples = 0;
  bool mHasTriggered = false;
  bool mActive = false;
  bool mOverload = false;
};

} // namespace syllabender
