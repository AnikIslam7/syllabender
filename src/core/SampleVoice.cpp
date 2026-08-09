#include "core/SampleVoice.h"

#include <algorithm>
#include <cmath>

namespace syllabender {

void SampleVoice::prepare(double sampleRate) {
  mOutputRate = std::max(8000.0, sampleRate);
  reset();
}

void SampleVoice::reset() {
  mSample = nullptr;
  mFrequency = 220.0;
  mTargetFrequency = 220.0;
  mPosition = 0.0;
  mEnvelope = 0.0;
  mVelocity = 1.0;
  mToneState = 0.0;
  mPlayingAttack = false;
  mSustainStarted = false;
  mGate = false;
  resetSustain();
}

void SampleVoice::setPack(const VoicePack* pack) {
  reset();
  mPack = pack;
}

bool SampleVoice::hasToken(Token token) const { return mPack && mPack->sample(token); }

void SampleVoice::noteOn(Token token, double frequencyHz, double velocity) {
  if (!mPack)
    return;
  mSample = mPack->sample(token);
  if (!mSample)
    return;
  mFrequency = mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
  mPosition = 0.0;
  mVelocity = std::clamp(velocity * 5.0, 0.2, 1.0);
  mPlayingAttack = !mSample->attack.empty();
  resetSustain();
  mGate = true;
}

void SampleVoice::noteOff() { mGate = false; }

void SampleVoice::setTargetFrequency(double frequencyHz) {
  mTargetFrequency = std::clamp(frequencyHz, kMinPitchHz, kMaxPitchHz);
}

double SampleVoice::readCubic(const std::vector<float>& samples, double position) {
  if (samples.empty())
    return 0.0;
  const double bounded = std::clamp(position, 0.0, static_cast<double>(samples.size() - 1));
  const auto index = static_cast<std::size_t>(std::floor(bounded));
  const double fraction = bounded - std::floor(bounded);
  const double y0 = samples[index > 0 ? index - 1 : index];
  const double y1 = samples[index];
  const double y2 = samples[std::min(index + 1, samples.size() - 1)];
  const double y3 = samples[std::min(index + 2, samples.size() - 1)];
  const double a0 = -0.5 * y0 + 1.5 * y1 - 1.5 * y2 + 0.5 * y3;
  const double a1 = y0 - 2.5 * y1 + 2.0 * y2 - 0.5 * y3;
  const double a2 = -0.5 * y0 + 0.5 * y2;
  return ((a0 * fraction + a1) * fraction + a2) * fraction + y1;
}

double SampleVoice::readWrappedLinear(const VoiceSample& sample, double position) {
  const double start = static_cast<double>(sample.loopStart);
  const double length = static_cast<double>(sample.loopEnd - sample.loopStart);
  if (length <= 1.0)
    return 0.0;
  while (position < start)
    position += length;
  while (position >= static_cast<double>(sample.loopEnd))
    position -= length;
  const auto index = static_cast<std::size_t>(std::floor(position));
  const auto next = index + 1 < sample.loopEnd ? index + 1 : sample.loopStart;
  const double fraction = position - std::floor(position);
  return sample.sustain[index] * (1.0 - fraction) + sample.sustain[next] * fraction;
}

void SampleVoice::resetSustain() {
  for (auto& grain : mGrains)
    grain = {};
  mSamplesToNextGrain = 0.0;
  mPitchMarkIndex = 0;
  mFallbackSourceCenter = mSample ? static_cast<double>(mSample->loopStart) : 0.0;
  mSustainStarted = false;
}

void SampleVoice::startGrain() {
  if (!mSample)
    return;
  auto available = std::find_if(mGrains.begin(), mGrains.end(), [](const Grain& grain) { return !grain.active; });
  if (available == mGrains.end())
    return;

  const double rootHz = 440.0 * std::pow(2.0, (mSample->rootMidi - 69.0) / 12.0);
  const double sourcePeriod = static_cast<double>(mSample->sampleRate) / rootHz;
  double center = mFallbackSourceCenter;
  if (!mSample->pitchMarks.empty()) {
    center = static_cast<double>(mSample->pitchMarks[mPitchMarkIndex]);
    mPitchMarkIndex = (mPitchMarkIndex + 1) % mSample->pitchMarks.size();
  } else {
    mFallbackSourceCenter += sourcePeriod;
    const double loopEnd = static_cast<double>(mSample->loopEnd);
    if (mFallbackSourceCenter >= loopEnd)
      mFallbackSourceCenter = static_cast<double>(mSample->loopStart) +
        std::fmod(mFallbackSourceCenter - static_cast<double>(mSample->loopStart),
                  static_cast<double>(mSample->loopEnd - mSample->loopStart));
  }

  // 2.5 source periods preserve the vocal tract shape and still overlap at E2.
  const double durationSeconds = 2.5 / rootHz;
  available->sourceCenter = center;
  available->age = 0;
  available->duration = std::max(16, static_cast<int>(std::ceil(durationSeconds * mOutputRate)));
  const double delta = 2.0 * 3.14159265358979323846 / std::max(1, available->duration - 1);
  available->windowCos = 1.0;
  available->windowSin = 0.0;
  available->deltaCos = std::cos(delta);
  available->deltaSin = std::sin(delta);
  available->active = true;
}

double SampleVoice::processSustain() {
  if (!mSample)
    return 0.0;
  if (!mSustainStarted) {
    mSustainStarted = true;
    mSamplesToNextGrain = 0.0;
  }
  if (mSamplesToNextGrain <= 0.0) {
    startGrain();
    mSamplesToNextGrain += mOutputRate / std::max(kMinPitchHz, mFrequency);
  }
  mSamplesToNextGrain -= 1.0;

  double sum = 0.0;
  double weight = 0.0;
  const double sourcePerOutput = static_cast<double>(mSample->sampleRate) / mOutputRate;
  for (auto& grain : mGrains) {
    if (!grain.active)
      continue;
    const double window = 0.5 - 0.5 * grain.windowCos;
    const double offset = (static_cast<double>(grain.age) - 0.5 * (grain.duration - 1)) * sourcePerOutput;
    sum += readWrappedLinear(*mSample, grain.sourceCenter + offset) * window;
    weight += window;
    const double nextCos = grain.windowCos * grain.deltaCos - grain.windowSin * grain.deltaSin;
    grain.windowSin = grain.windowSin * grain.deltaCos + grain.windowCos * grain.deltaSin;
    grain.windowCos = nextCos;
    if (++grain.age >= grain.duration)
      grain.active = false;
  }
  return weight > 1.0e-5 ? sum / weight : 0.0;
}

double SampleVoice::process(const EngineParameters& parameters) {
  if (!mSample)
    return 0.0;
  const double attack = std::max(0.0005, parameters.attackMs * 0.001);
  const double release = std::max(0.005, parameters.releaseMs * 0.001);
  const double coefficient = 1.0 - std::exp(-1.0 / ((mGate ? attack : release) * mOutputRate));
  mEnvelope += ((mGate ? 1.0 : 0.0) - mEnvelope) * coefficient;
  if (mEnvelope < 1.0e-8 && !mGate)
    return 0.0;

  const double glide = std::max(0.0001, parameters.glideMs * 0.001);
  mFrequency += (mTargetFrequency - mFrequency) * (1.0 - std::exp(-1.0 / (glide * mOutputRate)));
  const double targetMidi = 69.0 + 12.0 * std::log2(mFrequency / 440.0);
  const double attackRatio = std::pow(2.0, (targetMidi - mSample->rootMidi) / 12.0)
    * static_cast<double>(mSample->sampleRate) / mOutputRate;

  double value = 0.0;
  if (mPlayingAttack) {
    value = readCubic(mSample->attack, mPosition);
    const double crossfadeLength = std::min(mSample->sampleRate * 0.045,
                                            static_cast<double>(mSample->attack.size()) * 0.25);
    const double crossfadeStart = static_cast<double>(mSample->attack.size()) - crossfadeLength;
    if (crossfadeLength > 1.0 && mPosition >= crossfadeStart) {
      const double sustainPosition = mPosition - crossfadeStart;
      const double mix = std::clamp(sustainPosition / crossfadeLength, 0.0, 1.0);
      value = value * (1.0 - mix) + processSustain() * mix;
    }
    mPosition += attackRatio;
    if (mPosition >= mSample->attack.size()) {
      mPlayingAttack = false;
      mPosition = 0.0;
    }
  } else {
    value = processSustain();
  }

  // A gentle, level-independent polish keeps the recorded voice round without
  // smearing consonants or adding audio-thread state outside this instance.
  const double brightness = std::clamp(parameters.brightness, 0.0, 1.0);
  const double cutoff = 6500.0 + brightness * 6500.0;
  const double toneCoefficient = 1.0 - std::exp(-2.0 * 3.14159265358979323846 * cutoff / mOutputRate);
  mToneState += (value - mToneState) * toneCoefficient;
  const double polished = std::tanh(mToneState * 1.08) / std::tanh(1.08);
  return polished * dbToGain(mSample->gainDb) * mEnvelope * mVelocity;
}

} // namespace syllabender
