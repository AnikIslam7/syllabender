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
  void setTargetFrequency(double frequencyHz, bool immediate = false);
  double process(const EngineParameters& parameters);

private:
  struct PlaybackState {
    const VoiceSample* sample = nullptr;
    double position = 0.0;
    double attackEnd = 0.0;
    bool playingAttack = false;
  };

  static double maximumAttackSeconds(Token token);
  static double readCubic(const std::vector<float>& samples, double position);
  void beginVoiceTransition();
  double processPlayback(PlaybackState& state, double targetMidi);

  const VoicePack* mPack = nullptr;
  PlaybackState mLower;
  PlaybackState mUpper;
  double mUpperMix = 0.0;
  PlaybackState mFadingLower;
  PlaybackState mFadingUpper;
  double mFadingUpperMix = 0.0;
  double mFadingFrequency = 220.0;
  double mFadingVelocity = 1.0;
  int mCrossfadeSamplesRemaining = 0;
  int mCrossfadeSamplesTotal = 0;
  double mOutputRate = 48000.0;
  double mFrequency = 220.0;
  double mTargetFrequency = 220.0;
  double mEnvelope = 0.0;
  double mVelocity = 1.0;
  bool mGate = false;
  Token mToken = Token::Ah;
};

} // namespace syllabender
