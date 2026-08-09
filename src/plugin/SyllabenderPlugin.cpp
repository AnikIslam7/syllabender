#include "plugin/SyllabenderPlugin.h"

#include "IControls.h"
#include "IPlugPaths.h"
#include "IPlug_include_in_plug_src.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

namespace {

const IColor kInk{255, 35, 32, 52};
const IColor kCream{255, 255, 245, 222};
const IColor kTeal{255, 31, 192, 180};
const IColor kPink{255, 247, 109, 151};
const IColor kYellow{255, 255, 203, 92};
const IColor kPanel{255, 48, 45, 68};

class TrackingDisplayControl final : public IControl {
public:
  TrackingDisplayControl(const IRECT& bounds, SyllabenderPlugin& plugin)
  : IControl(bounds), mPlugin(plugin) {}

  void Draw(IGraphics& graphics) override {
    const auto state = mPlugin.trackingSnapshot();
    graphics.FillRoundRect(kPanel, mRECT, 12.0f);
    graphics.DrawRoundRect(state.overload ? kPink : kTeal, mRECT, 12.0f, nullptr, 2.0f);

    char noteText[64] = "--  waiting for guitar";
    if (state.frequencyHz > 0.0) {
      static constexpr const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(state.frequencyHz / 440.0)));
      const int note = ((midi % 12) + 12) % 12;
      std::snprintf(noteText, sizeof(noteText), "%s%d  %5.1f Hz  %+3.0f ct", names[note], midi / 12 - 1,
                    state.frequencyHz, state.cents);
    }
    graphics.DrawText(IText(18.0f, kCream, "Roboto-Regular", EAlign::Near), noteText, mRECT.GetPadded(-14.0f).GetFromTop(28.0f));

    const IRECT meter = mRECT.GetPadded(-14.0f).GetFromBottom(10.0f);
    graphics.FillRoundRect(kInk, meter, 5.0f);
    graphics.FillRoundRect(state.overload ? kPink : kTeal,
                           meter.FracRectHorizontal(static_cast<float>(std::clamp(state.inputLevel * 4.0, 0.0, 1.0))), 5.0f);
    graphics.DrawText(IText(11.0f, kCream, "Roboto-Regular", EAlign::Far),
                      state.voiced ? syllabender::tokenName(state.token).data() : "unvoiced",
                      mRECT.GetPadded(-14.0f).GetFromBottom(28.0f));
  }

private:
  SyllabenderPlugin& mPlugin;
};

class MascotControl final : public IControl {
public:
  MascotControl(const IRECT& bounds, SyllabenderPlugin& plugin)
  : IControl(bounds), mPlugin(plugin) {}

  void Draw(IGraphics& graphics) override {
    const auto state = mPlugin.trackingSnapshot();
    const float radius = std::min(mRECT.W(), mRECT.H()) * 0.42f;
    graphics.FillCircle(state.voiced ? kYellow : kCream, mRECT.MW(), mRECT.MH(), radius);
    graphics.DrawCircle(kInk, mRECT.MW(), mRECT.MH(), radius, nullptr, 3.0f);
    graphics.FillCircle(kInk, mRECT.MW() - radius * 0.35f, mRECT.MH() - radius * 0.15f, radius * 0.09f);
    graphics.FillCircle(kInk, mRECT.MW() + radius * 0.35f, mRECT.MH() - radius * 0.15f, radius * 0.09f);
    const float mouth = state.voiced ? radius * 0.22f : radius * 0.05f;
    graphics.FillEllipse(kPink, mRECT.MW(), mRECT.MH() + radius * 0.28f, radius * 0.28f, mouth);
  }

private:
  SyllabenderPlugin& mPlugin;
};

class PhraseStatusControl final : public ITextControl {
public:
  PhraseStatusControl(const IRECT& bounds, const char* text, SyllabenderPlugin& plugin)
  : ITextControl(bounds, text, IText(11.0f, kCream, "Roboto-Regular", EAlign::Near)), mPlugin(plugin) {}

  void Draw(IGraphics& graphics) override {
    graphics.DrawText(IText(11.0f, mPlugin.phraseHasInvalidTokens() ? kPink : kCream,
                            "Roboto-Regular", EAlign::Near), GetStr(), mRECT);
  }

private:
  SyllabenderPlugin& mPlugin;
};

IVStyle pedalStyle() {
  return DEFAULT_STYLE
    .WithColor(kBG, kPanel)
    .WithColor(kFG, kTeal)
    .WithColor(kPR, kPink)
    .WithColor(kFR, kInk)
    .WithColor(kHL, kYellow)
    .WithColor(kSH, kInk)
    .WithLabelText(IText(12.0f, kCream, "Roboto-Regular"))
    .WithValueText(IText(13.0f, kCream, "Roboto-Regular"));
}

} // namespace

SyllabenderPlugin::SyllabenderPlugin(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets)) {
  GetParam(kParamVoiceMode)->InitEnum("Voice Mode", 0, {"Ahh", "Lah", "Nya", "Scat", "Random", "Phrase"});
  GetParam(kParamPitchMode)->InitEnum("Pitch Mode", 0, {"Bend", "Snap"});
  GetParam(kParamSensitivity)->InitDouble("Tracking Sensitivity", 55.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamGate)->InitDouble("Input Gate", -45.0, -90.0, -18.0, 0.1, "dB");
  GetParam(kParamGlide)->InitDouble("Glide", 20.0, 0.0, 150.0, 0.1, "ms");
  GetParam(kParamFormant)->InitDouble("Formant Shift", 0.0, -12.0, 12.0, 0.01, "st");
  GetParam(kParamBrightness)->InitDouble("Brightness", 65.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamBreath)->InitDouble("Breath", 15.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamAttack)->InitDouble("Voice Attack", 8.0, 0.0, 80.0, 0.1, "ms");
  GetParam(kParamRelease)->InitDouble("Voice Release", 260.0, 20.0, 500.0, 0.1, "ms");
  GetParam(kParamDirect)->InitDouble("Direct", 0.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamVoiceLevel)->InitDouble("Voice Level", -3.0, -24.0, 6.0, 0.1, "dB");
  GetParam(kParamOutput)->InitDouble("Output", 0.0, -24.0, 6.0, 0.1, "dB");
  GetParam(kParamRestartOnPlay)->InitBool("Restart on Play", true);

  mEngine.setPhrase(mPhraseText.Get());
  mEngine.setRandomSeed(mRandomSeed);
  if (!loadBundledVoice()) {
    mSelectedPackID.Set("builtin");
    mPackStatus.Set("Bright Singer unavailable — using Retro Robot");
  }

  MakePreset("Soft Ahh", 0, 0, 55., -45., 25., 0., 55., 10., 14., 300., 0., -5., 0., 1);
  MakePreset("Bright Lah", 1, 0, 60., -45., 15., 2., 78., 12., 7., 260., 0., -3., 0., 1);
  MakePreset("Nya Lead", 2, 1, 68., -48., 8., 4., 82., 8., 4., 220., 0., -2., 0., 1);
  MakePreset("Scat Bot", 3, 0, 62., -46., 18., 1., 70., 18., 6., 240., 0., -3., 0., 1);
  MakePreset("Random Friend", 4, 1, 65., -47., 5., 3., 75., 20., 5., 220., 0., -4., 0., 1);
  MakePreset("Phrase Singer", 5, 0, 60., -46., 20., 0., 65., 15., 8., 280., 0., -3., 0., 1);

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* graphics) {
    if (graphics->NControls())
      return;

    graphics->AttachCornerResizer(EUIResizerMode::Scale, true);
    graphics->AttachPanelBackground(kInk);
    graphics->AttachTextEntryControl();
    graphics->AttachPopupMenuControl(IText(14.0f, kCream, "Roboto-Regular"));
    graphics->EnableMouseOver(true);
    graphics->EnableTooltips(true);
    graphics->LoadFont("Roboto-Regular", ROBOTO_FN);

    const auto style = pedalStyle();
    const IRECT bounds = graphics->GetBounds().GetPadded(-18.0f);
    const IRECT header = bounds.GetFromTop(76.0f);
    const IRECT footer = bounds.GetFromBottom(122.0f);
    const IRECT middle = bounds.GetReducedFromTop(84.0f).GetReducedFromBottom(130.0f);

    graphics->AttachControl(new ITextControl(header.GetFromLeft(250.0f).GetFromTop(34.0f), "SYLLABENDER",
      IText(27.0f, kCream, "Roboto-Regular", EAlign::Near)));
    graphics->AttachControl(new ITextControl(header.GetFromLeft(250.0f).GetFromBottom(24.0f), "make your guitar sing in syllables",
      IText(12.0f, kTeal, "Roboto-Regular", EAlign::Near)));
#ifdef APP_API
    graphics->AttachControl(new ITextControl(header.GetFromLeft(250.0f).GetFromBottom(11.0f),
      "Audio Settings: start at 48 kHz / 64 samples",
      IText(9.0f, kYellow, "Roboto-Regular", EAlign::Near)));
#endif
    graphics->AttachControl(new TrackingDisplayControl(header.GetFromRight(500.0f), *this), kCtrlTagTracking);

    const IRECT left = middle.GetFromLeft(188.0f);
    const IRECT center = middle.GetReducedFromLeft(198.0f).GetReducedFromRight(250.0f);
    const IRECT right = middle.GetFromRight(240.0f);

    graphics->AttachControl(new IVMenuButtonControl(left.GetFromTop(68.0f), kParamVoiceMode, "SYLLABLE MODE", style));
    graphics->AttachControl(new IVSwitchControl(left.GetFromBottom(52.0f), kParamPitchMode, "PITCH", style));
    graphics->AttachControl(new MascotControl(center, *this), kCtrlTagMascot);

    const std::array<std::pair<int, const char*>, 6> voiceKnobs = {{
      {kParamSensitivity, "TRACK"}, {kParamGate, "GATE"}, {kParamGlide, "GLIDE"},
      {kParamFormant, "FORMANT"}, {kParamBrightness, "BRIGHT"}, {kParamBreath, "BREATH"}
    }};
    for (int index = 0; index < static_cast<int>(voiceKnobs.size()); ++index) {
      const IRECT cell = right.GetGridCell(index, 2, 3).GetPadded(-4.0f).GetCentredInside(70.0f);
      graphics->AttachControl(new IVKnobControl(cell, voiceKnobs[index].first, voiceKnobs[index].second, style, true));
    }

    const IRECT phraseArea = footer.GetFromLeft(430.0f);
    graphics->AttachControl(new ITextControl(phraseArea.GetFromTop(18.0f), "PHRASE TOKENS",
      IText(11.0f, kTeal, "Roboto-Regular", EAlign::Near)));
    auto* phrase = new IEditableTextControl(phraseArea.GetReducedFromTop(22.0f).GetFromTop(40.0f), mPhraseText.Get(),
      IText(16.0f, kCream, "Roboto-Regular", EAlign::Near).WithTEColors(kPanel, kCream), kPanel);
    phrase->SetTextEntryLength(1024);
    phrase->SetActionFunction([this](IControl* control) {
      setPhraseText(control->As<IEditableTextControl>()->GetStr());
    });
    graphics->AttachControl(phrase, kCtrlTagPhrase);
    graphics->AttachControl(new PhraseStatusControl(phraseArea.GetReducedFromTop(66.0f).GetFromTop(18.0f),
      mPhraseStatus.Get(), *this), kCtrlTagPhraseStatus);
    graphics->AttachControl(new IVButtonControl(phraseArea.GetFromBottom(30.0f).GetFromLeft(96.0f),
      [this](IControl*) { resetSequence(); }, "RESET", style));
    graphics->AttachControl(new IVSwitchControl(phraseArea.GetFromBottom(30.0f).GetReducedFromLeft(108.0f).GetFromLeft(180.0f),
      kParamRestartOnPlay, "RESTART ON PLAY", style.WithShowValue(false)));

    const IRECT packArea = footer.GetReducedFromLeft(445.0f).GetFromLeft(154.0f);
    graphics->AttachControl(new ITextControl(packArea.GetFromTop(18.0f), "VOICE PACK",
      IText(11.0f, kTeal, "Roboto-Regular", EAlign::Near)));
    graphics->AttachControl(new ITextControl(packArea.GetReducedFromTop(20.0f).GetFromTop(30.0f), mPackStatus.Get(),
      IText(11.0f, kCream, "Roboto-Regular", EAlign::Near), kPanel), kCtrlTagPackStatus);
    graphics->AttachControl(new IVButtonControl(packArea.GetFromBottom(30.0f).SubRectHorizontal(3, 0),
      [this](IControl* caller) { showVoicePackMenu(caller); }, "SELECT", style));
    graphics->AttachControl(new IVButtonControl(packArea.GetFromBottom(30.0f).SubRectHorizontal(3, 1),
      [this, graphics](IControl*) { chooseVoicePack(graphics); }, "IMPORT", style));
    graphics->AttachControl(new IVButtonControl(packArea.GetFromBottom(30.0f).SubRectHorizontal(3, 2),
      [this, graphics](IControl*) { revealVoicePackFolder(graphics); }, "FOLDER", style));

    const IRECT outputArea = footer.GetFromRight(165.0f);
    const std::array<std::pair<int, const char*>, 5> outputKnobs = {{
      {kParamAttack, "ATTACK"}, {kParamRelease, "RELEASE"}, {kParamDirect, "DIRECT"},
      {kParamVoiceLevel, "VOICE"}, {kParamOutput, "OUTPUT"}
    }};
    for (int index = 0; index < static_cast<int>(outputKnobs.size()); ++index) {
      const IRECT cell = outputArea.GetGridCell(index, 2, 3).GetPadded(-3.0f).GetCentredInside(54.0f);
      graphics->AttachControl(new IVKnobControl(cell, outputKnobs[index].first, outputKnobs[index].second, style, true));
    }
  };
#endif
}

syllabender::EngineParameters SyllabenderPlugin::currentParameters() const {
  syllabender::EngineParameters parameters;
  parameters.voiceMode = static_cast<syllabender::VoiceMode>(GetParam(kParamVoiceMode)->Int());
  parameters.pitchMode = static_cast<syllabender::PitchMode>(GetParam(kParamPitchMode)->Int());
  parameters.sensitivity = GetParam(kParamSensitivity)->Value() / 100.0;
  parameters.gateDb = GetParam(kParamGate)->Value();
  parameters.glideMs = GetParam(kParamGlide)->Value();
  parameters.formantSemitones = GetParam(kParamFormant)->Value();
  parameters.brightness = GetParam(kParamBrightness)->Value() / 100.0;
  parameters.breath = GetParam(kParamBreath)->Value() / 100.0;
  parameters.attackMs = GetParam(kParamAttack)->Value();
  parameters.releaseMs = GetParam(kParamRelease)->Value();
  parameters.directLevel = GetParam(kParamDirect)->Value() / 100.0;
  parameters.voiceLevelDb = GetParam(kParamVoiceLevel)->Value();
  parameters.outputLevelDb = GetParam(kParamOutput)->Value();
  return parameters;
}

#if IPLUG_DSP
void SyllabenderPlugin::OnReset() {
  mEngine.prepare(GetSampleRate(), GetBlockSize());
  mEngine.setPhrase(mPhraseText.Get());
  mEngine.setRandomSeed(mRandomSeed);
}

void SyllabenderPlugin::ProcessBlock(sample** inputs, sample** outputs, int nFrames) {
  if (mPendingBuiltIn.exchange(false, std::memory_order_acq_rel))
    mEngine.clearVoicePack();
  if (const auto* pack = mPendingPack.exchange(nullptr, std::memory_order_acq_rel))
    mEngine.setVoicePack(pack);

  const bool transportRunning = GetTransportIsRunning();
  if (GetParam(kParamRestartOnPlay)->Bool() && transportRunning && !mTransportWasRunning)
    mEngine.resetSequence();
  mTransportWasRunning = transportRunning;

  const double* readInputs[2] = {nullptr, nullptr};
  const int inputChannels = std::min(NInChansConnected(), 2);
  for (int channel = 0; channel < inputChannels; ++channel)
    readInputs[channel] = inputs[channel];
  mEngine.process(readInputs, outputs, inputChannels, NOutChansConnected(), nFrames, currentParameters());
}
#endif

bool SyllabenderPlugin::SerializeState(IByteChunk& chunk) const {
  constexpr int stateVersion = 1;
  chunk.Put(&stateVersion);
  chunk.PutStr(mPhraseText.Get());
  chunk.PutStr(mSelectedPackID.Get());
  chunk.PutStr(mSelectedPackVersion.Get());
  chunk.Put(&mRandomSeed);
  return SerializeParams(chunk);
}

int SyllabenderPlugin::UnserializeState(const IByteChunk& chunk, int startPos) {
  int stateVersion = 0;
  startPos = chunk.Get(&stateVersion, startPos);
  if (stateVersion != 1)
    return -1;
  startPos = chunk.GetStr(mPhraseText, startPos);
  startPos = chunk.GetStr(mSelectedPackID, startPos);
  startPos = chunk.GetStr(mSelectedPackVersion, startPos);
  startPos = chunk.Get(&mRandomSeed, startPos);
  mEngine.setPhrase(mPhraseText.Get());
  mEngine.setRandomSeed(mRandomSeed);
  if (std::strcmp(mSelectedPackID.Get(), "builtin") == 0)
    mPendingBuiltIn.store(true, std::memory_order_release);
  else if (std::strcmp(mSelectedPackID.Get(), "io.github.anikislam7.syllabender.brightsinger") == 0)
    useBundledVoice();
  else if (!activateInstalledPack(mSelectedPackID.Get(), mSelectedPackVersion.Get()))
    setPackStatus("Missing pack — using Bright Singer");
  return UnserializeParams(chunk, startPos);
}

void SyllabenderPlugin::OnIdle() {
#if IPLUG_EDITOR
  if (auto* graphics = GetUI()) {
    if (auto* tracking = graphics->GetControlWithTag(kCtrlTagTracking)) tracking->SetDirty(false);
    if (auto* mascot = graphics->GetControlWithTag(kCtrlTagMascot)) mascot->SetDirty(false);
  }
#endif
}

#if IPLUG_EDITOR
void SyllabenderPlugin::OnUIOpen() {
  if (auto* graphics = GetUI()) {
    if (auto* phrase = graphics->GetControlWithTag(kCtrlTagPhrase)->As<IEditableTextControl>())
      phrase->SetStr(mPhraseText.Get());
    if (auto* phraseStatus = graphics->GetControlWithTag(kCtrlTagPhraseStatus)->As<ITextControl>())
      phraseStatus->SetStr(mPhraseStatus.Get());
    if (auto* packStatus = graphics->GetControlWithTag(kCtrlTagPackStatus)->As<ITextControl>())
      packStatus->SetStr(mPackStatus.Get());
  }
}
#endif

void SyllabenderPlugin::setPhraseText(const char* text) {
  mPhraseText.Set(text ? text : "");
  const auto result = mEngine.setPhrase(mPhraseText.Get());
  mPhraseHasInvalid.store(result.invalidTokens > 0, std::memory_order_relaxed);
  mPhraseStatus.SetFormatted(192, "%zu ready", result.validTokens);
  if (result.invalidTokens) {
    mPhraseStatus.Append(" · ignored: ");
    std::string_view phrase(mPhraseText.Get());
    std::size_t start = 0;
    std::size_t shown = 0;
    for (std::size_t index = 0; index <= phrase.size() && shown < 3; ++index) {
      const bool separator = index == phrase.size() || std::isspace(static_cast<unsigned char>(phrase[index])) || phrase[index] == ',';
      if (!separator) continue;
      if (index > start && syllabender::PhraseSequencer::parseToken(phrase.substr(start, index - start)) == syllabender::Token::Invalid) {
        if (shown++) mPhraseStatus.Append(",");
        mPhraseStatus.Append(std::string(phrase.substr(start, std::min<std::size_t>(24, index - start))).c_str());
      }
      start = index + 1;
    }
  }
  if (result.truncated)
    mPhraseStatus.Append(" · limited to 256");
  mPhraseStatus.Append(" · ");
  mPhraseStatus.Append(mSupportedTokens.Get());
#if IPLUG_EDITOR
  if (auto* graphics = GetUI())
    if (auto* status = graphics->GetControlWithTag(kCtrlTagPhraseStatus)->As<ITextControl>())
    {
      status->SetStr(mPhraseStatus.Get());
      status->SetDirty(false);
    }
#endif
}

void SyllabenderPlugin::resetSequence() { mEngine.resetSequence(); }

std::filesystem::path SyllabenderPlugin::voicePackRoot() const {
  WDL_String applicationSupport;
  AppSupportPath(applicationSupport, false);
  return std::filesystem::path(applicationSupport.Get()) / "Syllabender" / "VoicePacks";
}

bool SyllabenderPlugin::loadBundledVoice() {
  WDL_String resources;
  BundleResourcePath(resources, BUNDLE_ID);
  if (resources.GetLength() == 0)
    return false;
  auto loaded = syllabender::VoicePackLoader::load(
    std::filesystem::path(resources.Get()) / "BrightSinger.syllabenderpack");
  if (!loaded)
    return false;
  auto owned = std::make_shared<syllabender::VoicePack>(std::move(*loaded.pack));
  mBundledPack = owned;
  mOwnedPacks.push_back(owned);
  mEngine.setVoicePack(owned.get());
  mSelectedPackID.Set(owned->id.c_str());
  mSelectedPackVersion.Set(owned->version.c_str());
  mPackStatus.SetFormatted(256, "%s · %s", owned->name.c_str(), owned->version.c_str());
  return true;
}

void SyllabenderPlugin::chooseVoicePack(IGraphics* graphics) {
  if (!graphics) return;
  WDL_String directory;
  graphics->PromptForDirectory(directory, [this](const WDL_String& fileName, const WDL_String& path) {
    std::filesystem::path selected(path.Get());
    if (fileName.GetLength() != 0 && selected.extension() != ".syllabenderpack")
      selected /= fileName.Get();
    if (!selected.empty())
      importVoicePack(selected);
  });
}

void SyllabenderPlugin::showVoicePackMenu(IControl* caller) {
  if (!caller || !caller->GetUI()) return;
  mPackMenuIDs.clear();
  mPackMenu = std::make_unique<IPopupMenu>("Voice Packs");
  const int builtInFlags = std::strcmp(mSelectedPackID.Get(), "builtin") == 0 ? IPopupMenu::Item::kChecked : IPopupMenu::Item::kNoFlags;
  mPackMenu->AddItem(new IPopupMenu::Item("Retro Robot · procedural", builtInFlags, 0));
  if (mBundledPack) {
    const int singerFlags = mBundledPack->id == mSelectedPackID.Get() ? IPopupMenu::Item::kChecked : IPopupMenu::Item::kNoFlags;
    mPackMenu->AddItem(new IPopupMenu::Item("Bright Singer · recorded", singerFlags, 1));
  }

  std::error_code error;
  const auto root = voicePackRoot();
  if (std::filesystem::is_directory(root)) {
    for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
      if (error || !entry.is_directory()) continue;
      const auto loaded = syllabender::VoicePackLoader::load(entry.path());
      if (!loaded) continue;
      if (mBundledPack && loaded.pack->id == mBundledPack->id) continue;
      const int tag = static_cast<int>(mPackMenuIDs.size()) + 2;
      WDL_String label;
      label.SetFormatted(256, "%s · %s", loaded.pack->name.c_str(), loaded.pack->version.c_str());
      const int flags = loaded.pack->id == mSelectedPackID.Get() && loaded.pack->version == mSelectedPackVersion.Get()
        ? IPopupMenu::Item::kChecked : IPopupMenu::Item::kNoFlags;
      mPackMenu->AddItem(new IPopupMenu::Item(label.Get(), flags, tag));
      mPackMenuIDs.emplace_back(loaded.pack->id, loaded.pack->version);
    }
  }
  mPackMenu->SetFunction([this](IPopupMenu* menu) {
    const auto* item = menu ? menu->GetChosenItem() : nullptr;
    if (!item) return;
    if (item->GetTag() == 0) {
      useBuiltInVoice();
      return;
    }
    if (item->GetTag() == 1) {
      useBundledVoice();
      return;
    }
    const std::size_t index = static_cast<std::size_t>(item->GetTag() - 2);
    if (index < mPackMenuIDs.size()) {
      const auto& [id, version] = mPackMenuIDs[index];
      if (activateInstalledPack(id.c_str(), version.c_str())) {
        mSelectedPackID.Set(id.c_str());
        mSelectedPackVersion.Set(version.c_str());
        setPackStatus(mPackStatus.Get());
      }
    }
  });
  caller->GetUI()->CreatePopupMenu(*caller, *mPackMenu, caller->GetRECT());
}

void SyllabenderPlugin::importVoicePack(const std::filesystem::path& path) {
  auto loaded = syllabender::VoicePackLoader::load(path);
  if (!loaded) {
    setPackStatus(loaded.error.c_str());
    return;
  }

  std::error_code error;
  const auto root = voicePackRoot();
  std::filesystem::create_directories(root, error);
  for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
    if (error || !entry.is_directory())
      continue;
    const auto installed = syllabender::VoicePackLoader::load(entry.path());
    if (installed && installed.pack->id == loaded.pack->id) {
      setPackStatus("A pack with this ID is already installed");
      return;
    }
  }
  error.clear();
  const auto destination = root / path.filename();
  if (std::filesystem::exists(destination)) {
    setPackStatus("Pack already installed");
    return;
  }
  const auto staging = root / (path.filename().string() + ".importing");
  std::filesystem::remove_all(staging, error);
  error.clear();
  std::filesystem::copy(path, staging, std::filesystem::copy_options::recursive, error);
  if (error) {
    std::error_code cleanupError;
    std::filesystem::remove_all(staging, cleanupError);
    setPackStatus("Could not copy voice pack");
    return;
  }
  std::filesystem::rename(staging, destination, error);
  if (error) {
    std::error_code cleanupError;
    std::filesystem::remove_all(staging, cleanupError);
    setPackStatus("Could not finish voice-pack import");
    return;
  }

  auto owned = std::make_shared<syllabender::VoicePack>(std::move(*loaded.pack));
  mSelectedPackID.Set(owned->id.c_str());
  mSelectedPackVersion.Set(owned->version.c_str());
  mPackStatus.SetFormatted(256, "%s · %s", owned->name.c_str(), owned->version.c_str());
  mSupportedTokens.Set("supports ");
  for (std::size_t index = 0; index < owned->tokens.size(); ++index) {
    if (!owned->tokens[index]) continue;
    if (mSupportedTokens.GetLength() > 9) mSupportedTokens.Append(",");
    mSupportedTokens.Append(syllabender::kTokenNames[index].data());
  }
  mOwnedPacks.push_back(owned);
  mPendingPack.store(owned.get(), std::memory_order_release);
  const WDL_String phraseCopy(mPhraseText.Get());
  setPhraseText(phraseCopy.Get());
  setPackStatus(mPackStatus.Get());
}

bool SyllabenderPlugin::activateInstalledPack(const char* id, const char* version) {
  std::error_code error;
  const auto root = voicePackRoot();
  if (!std::filesystem::is_directory(root))
    return false;
  for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
    if (error || !entry.is_directory()) continue;
    auto loaded = syllabender::VoicePackLoader::load(entry.path());
    if (!loaded || loaded.pack->id != id || loaded.pack->version != version) continue;
    auto owned = std::make_shared<syllabender::VoicePack>(std::move(*loaded.pack));
    mPackStatus.SetFormatted(256, "%s · %s", owned->name.c_str(), owned->version.c_str());
    mOwnedPacks.push_back(owned);
    mSupportedTokens.Set("supports ");
    for (std::size_t index = 0; index < owned->tokens.size(); ++index) {
      if (!owned->tokens[index]) continue;
      if (mSupportedTokens.GetLength() > 9) mSupportedTokens.Append(",");
      mSupportedTokens.Append(syllabender::kTokenNames[index].data());
    }
    mPendingPack.store(owned.get(), std::memory_order_release);
    const WDL_String phraseCopy(mPhraseText.Get());
    setPhraseText(phraseCopy.Get());
    return true;
  }
  if (mBundledPack)
    mPendingPack.store(mBundledPack.get(), std::memory_order_release);
  else
    mPendingBuiltIn.store(true, std::memory_order_release);
  mSupportedTokens.Set("supports all 13 tokens");
  const WDL_String phraseCopy(mPhraseText.Get());
  setPhraseText(phraseCopy.Get());
  return false;
}

void SyllabenderPlugin::useBuiltInVoice() {
  mSelectedPackID.Set("builtin");
  mSelectedPackVersion.Set("1.0.0");
  mPendingBuiltIn.store(true, std::memory_order_release);
  mSupportedTokens.Set("supports all 13 tokens");
  const WDL_String phraseCopy(mPhraseText.Get());
  setPhraseText(phraseCopy.Get());
  setPackStatus("Retro Robot · procedural");
}

void SyllabenderPlugin::useBundledVoice() {
  if (!mBundledPack) {
    useBuiltInVoice();
    setPackStatus("Bright Singer unavailable — using Retro Robot");
    return;
  }
  mSelectedPackID.Set(mBundledPack->id.c_str());
  mSelectedPackVersion.Set(mBundledPack->version.c_str());
  mPendingPack.store(mBundledPack.get(), std::memory_order_release);
  mSupportedTokens.Set("supports all 13 tokens");
  const WDL_String phraseCopy(mPhraseText.Get());
  setPhraseText(phraseCopy.Get());
  mPackStatus.SetFormatted(256, "%s · %s", mBundledPack->name.c_str(), mBundledPack->version.c_str());
  setPackStatus(mPackStatus.Get());
}

void SyllabenderPlugin::revealVoicePackFolder(IGraphics* graphics) {
  std::error_code error;
  const auto root = voicePackRoot();
  std::filesystem::create_directories(root, error);
  WDL_String path(root.string().c_str());
  if (graphics) graphics->RevealPathInExplorerOrFinder(path, false);
}

void SyllabenderPlugin::setPackStatus(const char* status) {
  mPackStatus.Set(status ? status : "");
#if IPLUG_EDITOR
  if (auto* graphics = GetUI())
    if (auto* control = graphics->GetControlWithTag(kCtrlTagPackStatus)->As<ITextControl>())
    {
      control->SetStr(mPackStatus.Get());
      control->SetDirty(false);
    }
#endif
}
