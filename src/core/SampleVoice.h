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
  struct PlaybackState {
    const VoiceSample* sample = nullptr;
    double position = 0.0;
    bool playingAttack = false;
  };

  static double readCubic(const std::vector<float>& samples, double position);
  double processPlayback(PlaybackState& state, double targetMidi);

  const VoicePack* mPack = nullptr;
  PlaybackState mLower;
  PlaybackState mUpper;
  double mUpperMix = 0.0;
  double mOutputRate = 48000.0;
  double mFrequency = 220.0;
  double mTargetFrequency = 220.0;
  double mEnvelope = 0.0;
  double mVelocity = 1.0;
  bool mGate = false;
};

} // namespace syllabender
