#include "core/ProceduralVoice.h"

#include <algorithm>
#include <cmath>

namespace syllabender {
namespace {
constexpr double kPi = 3.14159265358979323846;
}

double ProceduralVoice::Resonator::process(double input, double frequency, double bandwidth, double sampleRate) {
  frequency = std::clamp(frequency, 40.0, sampleRate * 0.45);
  const double radius = std::exp(-kPi * bandwidth / sampleRate);
  const double coefficient = 2.0 * radius * std::cos(2.0 * kPi * frequency / sampleRate);
  const double output = (1.0 - radius) * input + coefficient * y1 - radius * radius * y2;
  y2 = y1;
  y1 = output;
  return output;
}

void ProceduralVoice::prepare(double sampleRate) {
  mSampleRate = std::max(8000.0, sampleRate);
  reset();
}

void ProceduralVoice::reset() {
  mPhase = 0.0;
  mFrequency = 220.0;
  mTargetFrequency = 220.0;
  mEnvelope = 0.0;
  mVelocity = 1.0;
  mTokenAgeSamples = 0.0;
  mGate = false;
  mToken = Token::Ah;
  for (auto& resonator : mResonators)
    resonator.reset();
}

void ProceduralVoice::noteOn(Token token, double frequencyHz, double velocity) {
  mToken = token == Token::Invalid ? Token::Ah : token;
  mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
  if (!active())
    mFrequency = mTargetFrequency;
  mVelocity = std::clamp(velocity * 5.0, 0.2, 1.0);
  mTokenAgeSamples = 0.0;
  mGate = true;
}

void ProceduralVoice::noteOff() { mGate = false; }

void ProceduralVoice::setTargetFrequency(double frequencyHz, bool immediate) {
  mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
  if (immediate)
    mFrequency = mTargetFrequency;
}

ProceduralVoice::Formants ProceduralVoice::formantsFor(Token token) {
  const auto vowel = [&](double f1, double f2, double f3) {
    return Formants{f1, f2, f3, 1.0, 0.55, 0.25, 0.0, 0.0, 0.0};
  };
  switch (token) {
    case Token::Ah: return vowel(800.0, 1150.0, 2900.0);
    case Token::Eh: return vowel(530.0, 1850.0, 2500.0);
    case Token::Ee: return vowel(300.0, 2350.0, 3000.0);
    case Token::Oh: return vowel(500.0, 850.0, 2600.0);
    case Token::Oo: return vowel(350.0, 700.0, 2500.0);
    case Token::La: return {800.0, 1150.0, 2900.0, 1.0, 0.55, 0.25, 32.0, 0.0, 0.0};
    case Token::Li: return {300.0, 2350.0, 3000.0, 1.0, 0.55, 0.25, 32.0, 0.0, 0.0};
    case Token::Loo: return {350.0, 700.0, 2500.0, 1.0, 0.55, 0.25, 32.0, 0.0, 0.0};
    case Token::Na: return {800.0, 1150.0, 2900.0, 1.0, 0.55, 0.25, 45.0, 0.85, 0.0};
    case Token::Nya: return {800.0, 1400.0, 2900.0, 1.0, 0.55, 0.25, 70.0, 0.75, 0.0};
    case Token::Ma: return {800.0, 1150.0, 2900.0, 1.0, 0.55, 0.25, 55.0, 1.0, 0.0};
    case Token::Pa: return {800.0, 1150.0, 2900.0, 1.0, 0.55, 0.25, 42.0, 0.0, 1.0};
    case Token::Ya: return {800.0, 1550.0, 2900.0, 1.0, 0.55, 0.25, 55.0, 0.1, 0.0};
    case Token::Invalid: break;
  }
  return vowel(800.0, 1150.0, 2900.0);
}

double ProceduralVoice::polyBlep(double phase, double increment) {
  if (phase < increment) {
    const double t = phase / increment;
    return t + t - t * t - 1.0;
  }
  if (phase > 1.0 - increment) {
    const double t = (phase - 1.0) / increment;
    return t * t + t + t + 1.0;
  }
  return 0.0;
}

double ProceduralVoice::noise() {
  mNoiseState ^= mNoiseState << 13u;
  mNoiseState ^= mNoiseState >> 17u;
  mNoiseState ^= mNoiseState << 5u;
  return static_cast<double>(static_cast<std::int32_t>(mNoiseState)) / 2147483648.0;
}

double ProceduralVoice::process(const EngineParameters& parameters) {
  const double attackSeconds = std::max(0.0005, parameters.attackMs * 0.001);
  const double releaseSeconds = std::max(0.005, parameters.releaseMs * 0.001);
  constexpr double kSettle60dB = 6.907755278982137;
  const double envelopeCoefficient = mGate
    ? 1.0 - std::exp(-kSettle60dB / (attackSeconds * mSampleRate))
    : 1.0 - std::exp(-kSettle60dB / (releaseSeconds * mSampleRate));
  mEnvelope += ((mGate ? 1.0 : 0.0) - mEnvelope) * envelopeCoefficient;
  if (mEnvelope < 1.0e-8 && !mGate)
    return 0.0;

  const double glideSeconds = std::max(0.0001, parameters.glideMs * 0.001);
  const double glideCoefficient = 1.0 - std::exp(-1.0 / (glideSeconds * mSampleRate));
  mFrequency += (mTargetFrequency - mFrequency) * glideCoefficient;

  const double increment = std::min(0.45, mFrequency / mSampleRate);
  double excitation = 2.0 * mPhase - 1.0;
  excitation -= polyBlep(mPhase, increment);
  mPhase += increment;
  if (mPhase >= 1.0)
    mPhase -= 1.0;

  const Formants formants = formantsFor(mToken);
  const double tokenMs = mTokenAgeSamples * 1000.0 / mSampleRate;
  const double consonant = formants.consonantMs > 0.0
    ? std::clamp(1.0 - tokenMs / formants.consonantMs, 0.0, 1.0)
    : 0.0;
  const double random = noise();
  const double plosiveBurst = formants.plosive * std::exp(-tokenMs / 7.0) * random;
  const double nasalTone = formants.nasal * consonant * std::sin(2.0 * kPi * 260.0 * mTokenAgeSamples / mSampleRate);
  const double breath = std::clamp(parameters.breath, 0.0, 1.0);
  excitation = excitation * (0.86 - 0.35 * consonant) + random * (breath * 0.18 + consonant * 0.18) + plosiveBurst + nasalTone * 0.25;

  const double formantMultiplier = std::pow(2.0, parameters.formantSemitones / 12.0);
  const double brightness = std::clamp(parameters.brightness, 0.0, 1.0);
  const double bandwidth = 65.0 + (1.0 - brightness) * 130.0;
  const double first = mResonators[0].process(excitation, formants.f1 * formantMultiplier, bandwidth, mSampleRate) * formants.a1;
  const double second = mResonators[1].process(excitation, formants.f2 * formantMultiplier, bandwidth * 1.35, mSampleRate) * formants.a2;
  const double third = mResonators[2].process(excitation, formants.f3 * formantMultiplier, bandwidth * 1.9, mSampleRate) * formants.a3 * (0.25 + brightness * 0.75);
  ++mTokenAgeSamples;
  return std::tanh((first + second + third) * 1.7) * mEnvelope * mVelocity * 0.75;
}

} // namespace syllabender
