#pragma once

#include "IPlug_include_in_plug_hdr.h"
#include "core/SyllabenderEngine.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

constexpr int kNumPresets = 6;

enum EParams {
  kParamVoiceMode = 0,
  kParamPitchMode,
  kParamSensitivity,
  kParamGate,
  kParamGlide,
  kParamFormant,
  kParamBrightness,
  kParamBreath,
  kParamAttack,
  kParamRelease,
  kParamDirect,
  kParamVoiceLevel,
  kParamOutput,
  kParamRestartOnPlay,
  kParamSkin,
  kNumParams,
};

enum ECtrlTags {
  kCtrlTagBackground = 100,
  kCtrlTagTracking,
  kCtrlTagPhrase,
  kCtrlTagSkin,
};

using namespace iplug;
using namespace igraphics;

class SyllabenderPlugin final : public Plugin {
public:
  explicit SyllabenderPlugin(const InstanceInfo& info);

  bool SerializeState(IByteChunk& chunk) const override;
  int UnserializeState(const IByteChunk& chunk, int startPos) override;
  void OnIdle() override;

#if IPLUG_DSP
  void OnReset() override;
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

#if IPLUG_EDITOR
  void OnUIOpen() override;
  bool OnHostRequestingSupportedViewConfiguration(int width, int height) override { return true; }
#endif

  syllabender::TrackingSnapshot trackingSnapshot() const { return mEngine.snapshot(); }
  bool phraseModeSelected() const { return GetParam(kParamVoiceMode)->Int() == 5; }
  bool darkSkinSelected() const { return GetParam(kParamSkin)->Bool(); }
  bool phraseHasInvalidTokens() const { return mPhraseHasInvalid.load(std::memory_order_relaxed); }
  void setPhraseText(const char* text);
  void resetSequence();
  void chooseVoicePack(IGraphics* graphics);
  void showVoicePackMenu(IControl* caller);
  void useBuiltInVoice();
  void useBundledVoice();
  void revealVoicePackFolder(IGraphics* graphics);

private:
  syllabender::EngineParameters currentParameters() const;
  std::filesystem::path voicePackRoot() const;
  void importVoicePack(const std::filesystem::path& path);
  bool activateInstalledPack(const char* id, const char* version);
  bool loadBundledVoice();
  void setPackStatus(const char* status);

  syllabender::SyllabenderEngine mEngine;
  WDL_String mPhraseText{"la nya ah"};
  WDL_String mSelectedPackID{"io.github.anikislam7.syllabender.brightsinger"};
  WDL_String mSelectedPackVersion{"1.1.0"};
  WDL_String mPackStatus{"Bright Singer · 1.1.0"};
  WDL_String mPhraseStatus{"3 ready · supports all 13 tokens"};
  WDL_String mSupportedTokens{"supports all 13 tokens"};
  std::uint32_t mRandomSeed = 0x51A6B3D2u;
  bool mTransportWasRunning = false;

  std::vector<std::shared_ptr<const syllabender::VoicePack>> mOwnedPacks;
  std::shared_ptr<const syllabender::VoicePack> mBundledPack;
  std::unique_ptr<IPopupMenu> mPackMenu;
  std::vector<std::pair<std::string, std::string>> mPackMenuIDs;
  std::atomic<const syllabender::VoicePack*> mPendingPack{nullptr};
  std::atomic<bool> mPendingBuiltIn{false};
  std::atomic<bool> mPhraseHasInvalid{false};
};
