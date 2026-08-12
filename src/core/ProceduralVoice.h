#pragma once

#include "core/Types.h"

#include <array>
#include <cstdint>

namespace syllabender {

class ProceduralVoice {
public:
  void prepare(double sampleRate);
  void reset();
  void noteOn(Token token, double frequencyHz, double velocity);
  void noteOff();
  void setTargetFrequency(double frequencyHz, bool immediate = false);
  double process(const EngineParameters& parameters);
  bool active() const { return mEnvelope > 1.0e-5 || mGate; }

private:
  struct Formants {
    double f1;
    double f2;
    double f3;
    double a1;
    double a2;
    double a3;
    double consonantMs;
    double nasal;
    double plosive;
  };

  struct Resonator {
    double y1 = 0.0;
    double y2 = 0.0;
    double process(double input, double frequency, double bandwidth, double sampleRate);
    void reset() { y1 = y2 = 0.0; }
  };

  static Formants formantsFor(Token token);
  static double polyBlep(double phase, double increment);
  double noise();

  double mSampleRate = 48000.0;
  double mPhase = 0.0;
  double mFrequency = 220.0;
  double mTargetFrequency = 220.0;
  double mEnvelope = 0.0;
  double mVelocity = 1.0;
  double mTokenAgeSamples = 0.0;
  bool mGate = false;
  Token mToken = Token::Ah;
  std::uint32_t mNoiseState = 0xC001CAFEu;
  std::array<Resonator, 3> mResonators{};
};

} // namespace syllabender
