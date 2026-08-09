#pragma once

#include "core/Types.h"
#include "core/VoicePack.h"

#include <array>

namespace syllabender {

class SampleVoice {
public:
  void prepare(double sampleRate);
  void reset();
  void setPack(const VoicePack* pack);
  bool hasToken(Token token) const;
  void noteOn(Token token, double frequencyHz, double velocity);
  void noteOff();
  void setTargetFrequency(double frequencyHz);
  double process(const EngineParameters& parameters);

private:
  struct Grain {
    double sourceCenter = 0.0;
    double windowCos = 1.0;
    double windowSin = 0.0;
    double deltaCos = 1.0;
    double deltaSin = 0.0;
    int age = 0;
    int duration = 0;
    bool active = false;
  };

  static double readCubic(const std::vector<float>& samples, double position);
  static double readWrappedLinear(const VoiceSample& sample, double position);
  void resetSustain();
  void startGrain();
  double processSustain();

  const VoicePack* mPack = nullptr;
  const VoiceSample* mSample = nullptr;
  double mOutputRate = 48000.0;
  double mFrequency = 220.0;
  double mTargetFrequency = 220.0;
  double mPosition = 0.0;
  double mEnvelope = 0.0;
  double mVelocity = 1.0;
  double mSamplesToNextGrain = 0.0;
  double mFallbackSourceCenter = 0.0;
  double mToneState = 0.0;
  std::size_t mPitchMarkIndex = 0;
  std::array<Grain, 64> mGrains{};
  bool mPlayingAttack = false;
  bool mSustainStarted = false;
  bool mGate = false;
};

} // namespace syllabender
