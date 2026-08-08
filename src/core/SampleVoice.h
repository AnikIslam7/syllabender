#pragma once

#include "core/Types.h"
#include "core/VoicePack.h"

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
  static double readLinear(const std::vector<float>& samples, double position);

  const VoicePack* mPack = nullptr;
  const VoiceSample* mSample = nullptr;
  double mOutputRate = 48000.0;
  double mFrequency = 220.0;
  double mTargetFrequency = 220.0;
  double mPosition = 0.0;
  double mEnvelope = 0.0;
  double mVelocity = 1.0;
  bool mPlayingAttack = false;
  bool mGate = false;
};

} // namespace syllabender

