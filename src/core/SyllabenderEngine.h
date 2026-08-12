#pragma once

#include "core/OnsetDetector.h"
#include "core/PhraseSequencer.h"
#include "core/PitchTracker.h"
#include "core/ProceduralVoice.h"
#include "core/SampleVoice.h"
#include "core/Types.h"

#include <atomic>
#include <cstdint>
#include <string_view>

namespace syllabender {

class SyllabenderEngine {
public:
  void prepare(double sampleRate, int maximumBlockSize);
  void reset();
  void process(const double* const* inputs, double* const* outputs, int inputChannels, int outputChannels,
               int frameCount, const EngineParameters& parameters);

  PhraseSequencer::ParseResult setPhrase(std::string_view phrase);
  void setRandomSeed(std::uint32_t seed);
  void setVoicePack(const VoicePack* pack);
  void clearVoicePack();
  void resetSequence();
  TrackingSnapshot snapshot() const;

private:
  static double snapFrequency(double frequencyHz);
  double stabilizeActivePitch(double frequencyHz, bool recentPickedOnset);
  void triggerVoice(double trackedPitch, double velocity, const EngineParameters& parameters);

  double mSampleRate = 48000.0;
  OnsetDetector mOnset;
  PitchTracker mPitch;
  PhraseSequencer mSequencer;
  ProceduralVoice mVoice;
  SampleVoice mSampleVoice;
  const VoicePack* mVoicePack = nullptr;
  bool mUsingSampleVoice = false;
  double mLastPitchHz = 0.0;
  double mConfidence = 0.0;
  int mPendingOnsetSamples = 0;
  int mSamplesSinceReliablePitch = 0;
  int mConfirmedPitchFrames = 0;
  double mCandidatePitchHz = 0.0;
  double mAcceptedPitchHz = 0.0;
  double mJumpCandidatePitchHz = 0.0;
  int mJumpCandidateFrames = 0;
  int mSamplesSincePickedOnset = -1;
  bool mPendingOnset = false;
  bool mVoiceActive = false;

  std::atomic<double> mSnapshotFrequency{0.0};
  std::atomic<double> mSnapshotVoiceFrequency{0.0};
  std::atomic<double> mSnapshotConfidence{0.0};
  std::atomic<double> mSnapshotLevel{0.0};
  std::atomic<double> mSnapshotCents{0.0};
  std::atomic<bool> mSnapshotVoiced{false};
  std::atomic<bool> mSnapshotOverload{false};
  std::atomic<int> mSnapshotToken{0};
};

} // namespace syllabender
