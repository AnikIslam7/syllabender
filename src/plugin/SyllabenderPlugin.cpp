#include "plugin/SyllabenderPlugin.h"

#include "IControls.h"
#include "IPlugPaths.h"
#include "IPlug_include_in_plug_src.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace {

const IColor kDeepBlue{255, 24, 54, 118};
const IColor kRoyalBlue{255, 42, 99, 190};
const IColor kGoldenYellow{255, 255, 207, 48};
const IColor kBrightRed{255, 232, 62, 62};
const IColor kForestGreen{255, 56, 139, 77};
const IColor kEarthBrown{255, 137, 92, 53};
const IColor kPureWhite{255, 255, 255, 255};
const IColor kCloudGrey{255, 232, 237, 239};
const IColor kSteelGrey{255, 127, 142, 151};
const IColor kCRTBlack{255, 4, 20, 11};
const IColor kCRTDarkGreen{255, 7, 47, 24};
const IColor kPhosphorGreen{255, 89, 255, 141};
const IColor kPhosphorDim{255, 29, 139, 72};

class StompboxBackgroundControl final : public IControl {
public:
  StompboxBackgroundControl(const IRECT& bounds, int parameter,
                            const IBitmap& lightBitmap, const IBitmap& darkBitmap)
  : IControl(bounds, parameter), mLightBitmap(lightBitmap), mDarkBitmap(darkBitmap) {}

  void Draw(IGraphics& graphics) override {
    const float target = GetValue() >= 0.5 ? 1.0f : 0.0f;
    if (!mHasDrawn) {
      mBlend = target;
      mHasDrawn = true;
    } else {
      mBlend += (target - mBlend) * 0.16f;
      if (std::abs(target - mBlend) < 0.002f)
        mBlend = target;
    }

    graphics.DrawBitmap(mLightBitmap, mRECT, 1);
    const IBlend darkBlend(EBlend::Default, mBlend);
    graphics.DrawBitmap(mDarkBitmap, mRECT, 1, &darkBlend);
    const IRECT face = mRECT.GetPadded(-12.0f);
    graphics.DrawRoundRect(kPureWhite, face, 22.0f, nullptr, 3.0f);
    graphics.DrawRoundRect(kRoyalBlue, face.GetPadded(-3.0f), 19.0f, nullptr, 1.5f);
    for (const auto& screw : std::array<IRECT, 4>{
           IRECT(face.L + 3.0f, face.T + 3.0f, face.L + 17.0f, face.T + 17.0f),
           IRECT(face.R - 17.0f, face.T + 3.0f, face.R - 3.0f, face.T + 17.0f),
           IRECT(face.L + 3.0f, face.B - 17.0f, face.L + 17.0f, face.B - 3.0f),
           IRECT(face.R - 17.0f, face.B - 17.0f, face.R - 3.0f, face.B - 3.0f)}) {
      graphics.FillEllipse(kCloudGrey, screw);
      graphics.DrawEllipse(kSteelGrey, screw, nullptr, 1.0f);
      graphics.DrawLine(kDeepBlue, screw.L + 3.0f, screw.MH(), screw.R - 3.0f, screw.MH(), nullptr, 1.5f);
    }
  }

private:
  IBitmap mLightBitmap;
  IBitmap mDarkBitmap;
  float mBlend = 0.0f;
  bool mHasDrawn = false;
};

class SkinSliderControl final : public IControl {
public:
  SkinSliderControl(const IRECT& bounds, int parameter)
  : IControl(bounds, parameter) { SetTooltip("Switch between the garden and karaoke skins"); }

  void Draw(IGraphics& graphics) override {
    const float target = GetValue() >= 0.5 ? 1.0f : 0.0f;
    if (!mHasDrawn) {
      mPosition = target;
      mHasDrawn = true;
    } else {
      mPosition += (target - mPosition) * 0.22f;
      if (std::abs(target - mPosition) < 0.002f)
        mPosition = target;
    }

    const float pillRadius = mRECT.H() * 0.5f;
    const IRECT shadow = mRECT.GetTranslated(3.0f, 4.0f);
    graphics.FillRoundRect(IColor(155, 8, 20, 46), shadow, pillRadius);
    graphics.FillRoundRect(IColor(235, 8, 25, 60), mRECT, pillRadius);
    graphics.DrawRoundRect(kPureWhite, mRECT, pillRadius, nullptr, 2.0f);

    const IRECT track = mRECT.GetPadded(-3.0f);
    const float handleRadius = track.H() * 0.5f;
    const float handleX = track.L + handleRadius +
      (track.W() - handleRadius * 2.0f) * mPosition;
    graphics.FillRoundRect(IColor(225, 14, 38, 86), track, handleRadius);
    graphics.FillCircle(IColor(125, 5, 12, 30), handleX + 2.0f, track.MH() + 2.0f, handleRadius - 1.0f);
    graphics.FillCircle(mPosition < 0.5f ? kGoldenYellow : kRoyalBlue,
      handleX, track.MH(), handleRadius - 1.5f);
    graphics.DrawCircle(kPureWhite, handleX, track.MH(), handleRadius - 1.5f, nullptr, 1.5f);
    graphics.DrawArc(IColor(150, 255, 255, 255), handleX - 0.5f, track.MH() - 0.5f,
      handleRadius - 3.0f, -120.0f, 25.0f, nullptr, 1.5f);

    if (target < 0.5f) {
      graphics.DrawText(IText(10.5f, kPureWhite, "Roboto-Bold", EAlign::Center), "Dark",
        IRECT(track.MW() + 2.0f, track.T, track.R - 2.0f, track.B));
    } else {
      graphics.DrawText(IText(10.5f, kPureWhite, "Roboto-Bold", EAlign::Center), "Light",
        IRECT(track.L + 2.0f, track.T, track.MW() - 2.0f, track.B));
    }
  }

  void OnMouseDown(float x, float, const IMouseMod&) override { chooseFromX(x); }
  void OnMouseDrag(float x, float, float, float, const IMouseMod&) override { chooseFromX(x); }

private:
  void chooseFromX(float x) {
    SetValueFromUserInput(x >= mRECT.MW() ? 1.0 : 0.0);
    SetDirty(false);
  }

  float mPosition = 0.0f;
  bool mHasDrawn = false;
};

class TrackingDisplayControl final : public IControl {
public:
  TrackingDisplayControl(const IRECT& bounds, SyllabenderPlugin& plugin)
  : IControl(bounds), mPlugin(plugin) {}

  void Draw(IGraphics& graphics) override {
    const auto state = mPlugin.trackingSnapshot();
    graphics.FillRoundRect(kDeepBlue, mRECT, 8.0f);
    graphics.DrawRoundRect(state.overload ? kBrightRed : kGoldenYellow, mRECT, 8.0f, nullptr, 2.0f);

    char noteText[64] = "--  waiting for guitar";
    if (state.frequencyHz > 0.0) {
      static constexpr const char* names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
      const int midi = static_cast<int>(std::lround(69.0 + 12.0 * std::log2(state.frequencyHz / 440.0)));
      const int note = ((midi % 12) + 12) % 12;
      std::snprintf(noteText, sizeof(noteText), "%s%d  %5.1f Hz  %+3.0f ct", names[note], midi / 12 - 1,
                    state.frequencyHz, state.cents);
    }
    graphics.DrawText(IText(15.0f, kPureWhite, "Roboto-Regular", EAlign::Near), noteText, mRECT.GetPadded(-11.0f).GetFromTop(23.0f));

    const IRECT meter = mRECT.GetPadded(-11.0f).GetFromBottom(7.0f);
    graphics.FillRoundRect(kRoyalBlue, meter, 3.5f);
    graphics.FillRoundRect(state.overload ? kBrightRed : kForestGreen,
                           meter.FracRectHorizontal(static_cast<float>(std::clamp(state.inputLevel * 4.0, 0.0, 1.0))), 5.0f);
    graphics.DrawText(IText(10.0f, kGoldenYellow, "Roboto-Regular", EAlign::Far),
                      state.voiced ? syllabender::tokenName(state.token).data() : "unvoiced",
                      mRECT.GetPadded(-11.0f).GetFromBottom(22.0f));
  }

private:
  SyllabenderPlugin& mPlugin;
};

class ModeKnobControl final : public IKnobControlBase {
public:
  ModeKnobControl(const IRECT& bounds, int parameter)
  : IKnobControlBase(bounds, parameter, EDirection::Vertical, 1.35) {
    mHideCursorOnDrag = false;
    SetTooltip("Drag the knob vertically or click a mode label");
  }

  void Draw(IGraphics& graphics) override {
    static constexpr std::array<const char*, 6> labels = {
      "AHH", "LAH", "NYA", "SCAT", "RANDOM", "PHRASE"
    };
    const int selected = std::clamp(static_cast<int>(std::lround(GetValue() * 5.0)), 0, 5);
    const IRECT titleBounds(mRECT.L + 92.0f, mRECT.T + 1.0f, mRECT.R - 92.0f, mRECT.T + 28.0f);
    graphics.DrawText(IText(17.0f, IColor(190, 16, 47, 90), "Roboto-Bold", EAlign::Center),
      "SYLLABLE MODE", titleBounds.GetTranslated(3.0f, 3.0f));
    graphics.DrawText(IText(17.0f, kDeepBlue, "Roboto-Bold", EAlign::Center),
      "SYLLABLE MODE", titleBounds.GetTranslated(1.5f, 1.5f));
    graphics.DrawText(IText(17.0f, kPureWhite, "Roboto-Bold", EAlign::Center),
      "SYLLABLE MODE", titleBounds);

    for (int index = 0; index < 6; ++index) {
      const auto bounds = labelBounds(index);
      const bool active = index == selected;
      graphics.DrawText(IText(14.0f, IColor(210, 15, 42, 82),
          "Roboto-Bold", EAlign::Center), labels[index], bounds.GetTranslated(3.0f, 3.0f));
      graphics.DrawText(IText(14.0f, kDeepBlue,
          "Roboto-Bold", EAlign::Center), labels[index], bounds.GetTranslated(1.5f, 1.5f));
      graphics.DrawText(IText(14.0f,
          active ? kGoldenYellow : kPureWhite, "Roboto-Bold", EAlign::Center), labels[index], bounds);
      const IRECT lamp(bounds.L - 2.0f, bounds.MH() - 4.0f, bounds.L + 6.0f, bounds.MH() + 4.0f);
      graphics.FillEllipse(kDeepBlue, lamp.GetPadded(2.0f));
      graphics.FillEllipse(active ? kBrightRed : kCloudGrey, lamp);
    }

    const auto dial = knobBounds();
    const float cx = dial.MW();
    const float cy = dial.MH();
    const float radius = dial.W() * 0.5f;
    graphics.FillCircle(IColor(150, 30, 40, 55), cx + 6.0f, cy + 8.0f, radius + 7.0f);
    graphics.FillCircle(kDeepBlue, cx, cy, radius + 6.0f);
    graphics.FillCircle(kSteelGrey, cx, cy, radius + 2.0f);
    graphics.FillCircle(kCloudGrey, cx - 1.0f, cy - 2.0f, radius - 3.0f);
    graphics.FillCircle(kRoyalBlue, cx, cy, radius - 8.0f);
    graphics.FillCircle(kDeepBlue, cx + 4.0f, cy + 5.0f, radius - 14.0f);
    graphics.FillCircle(kRoyalBlue, cx - 3.0f, cy - 4.0f, radius - 16.0f);
    graphics.DrawArc(kPureWhite, cx - 1.0f, cy - 1.0f, radius - 11.0f, -115.0f, 35.0f, nullptr, 3.0f);
    graphics.DrawArc(kDeepBlue, cx + 2.0f, cy + 3.0f, radius - 10.0f, 65.0f, 150.0f, nullptr, 4.0f);
    graphics.FillEllipse(IColor(110, 255, 255, 255),
      IRECT(cx - radius * 0.48f, cy - radius * 0.50f, cx - radius * 0.10f, cy - radius * 0.25f));

    const float angle = -135.0f + static_cast<float>(selected) * 54.0f;
    graphics.DrawRadialLine(kGoldenYellow, cx, cy, angle, radius * 0.18f, radius * 0.68f, nullptr, 7.0f);
    graphics.DrawRadialLine(kPureWhite, cx - 1.0f, cy - 1.0f, angle, radius * 0.22f, radius * 0.60f, nullptr, 2.0f);
    graphics.FillCircle(kSteelGrey, cx + 2.0f, cy + 3.0f, 8.0f);
    graphics.FillCircle(kPureWhite, cx - 1.0f, cy - 1.0f, 6.0f);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override {
    for (int index = 0; index < 6; ++index) {
      if (labelBounds(index).Contains(x, y)) {
        SetValueFromUserInput(static_cast<double>(index) / 5.0);
        return;
      }
    }
    IKnobControlBase::OnMouseDown(x, y, mod);
  }

  void OnMouseUp(float x, float y, const IMouseMod& mod) override {
    if (!mMouseDown) return;
    IKnobControlBase::OnMouseUp(x, y, mod);
    snapToMode();
  }

  void OnMouseWheel(float x, float y, const IMouseMod& mod, float delta) override {
    IKnobControlBase::OnMouseWheel(x, y, mod, delta);
    snapToMode();
  }

protected:
  IRECT GetKnobDragBounds() override { return knobBounds(); }

private:
  IRECT knobBounds() const {
    const float centerY = mRECT.T + 132.0f;
    return IRECT(mRECT.MW() - 48.0f, centerY - 48.0f,
                 mRECT.MW() + 48.0f, centerY + 48.0f);
  }

  IRECT labelBounds(int index) const {
    const float angle = -135.0f + static_cast<float>(index) * 54.0f;
    const float radians = DegToRad(angle - 90.0f);
    const float rightSideNudge = index >= 3 ? 24.0f : 0.0f;
    const float centerX = mRECT.MW() + std::cos(radians) * 100.0f + rightSideNudge;
    const float centerY = mRECT.T + 132.0f + std::sin(radians) * 100.0f;
    return IRECT(centerX - 38.0f, centerY - 12.0f, centerX + 38.0f, centerY + 12.0f);
  }

  void snapToMode() {
    const double snapped = std::round(GetValue() * 5.0) / 5.0;
    SetValueFromUserInput(snapped);
  }
};

class PhraseTokenControl final : public IControl {
public:
  PhraseTokenControl(const IRECT& bounds, SyllabenderPlugin& plugin, const char* phrase)
  : IControl(bounds), mPlugin(plugin) { SetPhrase(phrase); }

  void Draw(IGraphics& graphics) override {
    const bool powered = mPlugin.phraseModeSelected();
    const bool darkSkin = mPlugin.darkSkinSelected();
    if (powered != mWasPowered) {
      mWasPowered = powered;
      mPowerFrame = 0;
    }
    ++mAnimationTick;

    if (darkSkin) {
      const IRECT shadow = mRECT.GetTranslated(5.0f, 6.0f);
      graphics.FillRoundRect(IColor(150, 25, 35, 40), shadow, 15.0f);
    }
    graphics.FillRoundRect(kDeepBlue, mRECT, 15.0f);
    graphics.DrawRoundRect(darkSkin ? kSteelGrey : kRoyalBlue, mRECT, 15.0f, nullptr, 3.0f);
    const IRECT glass = mRECT.GetPadded(-8.0f);
    graphics.FillRoundRect(kCRTBlack, glass, 10.0f);
    graphics.DrawRoundRect(darkSkin ? kSteelGrey : kRoyalBlue, glass, 10.0f, nullptr, 2.0f);

    const IRECT powerLamp(glass.R - 18.0f, glass.T + 8.0f, glass.R - 10.0f, glass.T + 16.0f);
    graphics.FillEllipse(powered ? kPhosphorGreen : kPhosphorDim, powerLamp);

    if (!powered) {
      for (float y = glass.T + 5.0f; y < glass.B - 4.0f; y += 7.0f)
        graphics.DrawLine(IColor(18, 89, 255, 141), glass.L + 5.0f, y, glass.R - 5.0f, y, nullptr, 1.0f);
      graphics.DrawText(IText(13.0f, kPhosphorDim, "Roboto-Bold", EAlign::Center),
        "PHRASE MONITOR  ·  STANDBY", glass);
      return;
    }

    if (mPowerFrame < 13) {
      const float expansion = std::max(0.025f, static_cast<float>(mPowerFrame) / 12.0f);
      const float halfHeight = (glass.H() - 8.0f) * 0.5f * expansion;
      const IRECT boot(glass.L + 4.0f, glass.MH() - halfHeight,
                       glass.R - 4.0f, glass.MH() + halfHeight);
      graphics.FillRoundRect(kCRTDarkGreen, boot, std::min(8.0f, halfHeight));
      graphics.DrawLine(kPhosphorGreen, glass.L + 12.0f, glass.MH(), glass.R - 12.0f,
        glass.MH(), nullptr, std::max(1.0f, 5.0f - static_cast<float>(mPowerFrame) * 0.25f));
      ++mPowerFrame;
      return;
    }

    graphics.FillRoundRect(kCRTDarkGreen, glass.GetPadded(-3.0f), 8.0f);
    for (float y = glass.T + 5.0f; y < glass.B - 4.0f; y += 6.0f)
      graphics.DrawLine(IColor(30, 89, 255, 141), glass.L + 5.0f, y, glass.R - 5.0f, y, nullptr, 1.0f);
    const float sweepY = glass.T + std::fmod(static_cast<float>(mAnimationTick) * 2.3f, glass.H());
    graphics.DrawLine(IColor(65, 89, 255, 141), glass.L + 7.0f, sweepY,
      glass.R - 7.0f, sweepY, nullptr, 2.0f);

    graphics.DrawText(IText(10.0f, kPhosphorGreen, "Roboto-Bold", EAlign::Near),
      "SYLLABLES  ·  CLICK OR DRAG TO ADD", paletteBounds().GetFromTop(15.0f));
    for (int index = 0; index < static_cast<int>(syllabender::kTokenNames.size()); ++index) {
      const auto token = static_cast<syllabender::Token>(index);
      drawChip(graphics, paletteChip(index), token, kCRTBlack, false);
    }

    graphics.DrawText(IText(10.0f, kPhosphorGreen, "Roboto-Bold", EAlign::Near),
      "PHRASE  ·  DRAG TO REORDER  ·  x TO REMOVE", sequenceBounds().GetFromTop(15.0f));
    if (mTokens.empty()) {
      graphics.DrawText(IText(13.0f, kPhosphorDim, "Roboto-Bold", EAlign::Center),
        "Choose a syllable above", sequenceBounds().GetReducedFromTop(20.0f));
    }
    const int visible = std::min<int>(static_cast<int>(mTokens.size()), kMaxVisibleTokens);
    for (int index = 0; index < visible; ++index)
      drawChip(graphics, sequenceChip(index), mTokens[static_cast<std::size_t>(index)], kPhosphorDim, true);
    if (static_cast<int>(mTokens.size()) > visible) {
      char extra[32];
      std::snprintf(extra, sizeof(extra), "+%d", static_cast<int>(mTokens.size()) - visible);
      graphics.DrawText(IText(11.0f, kPhosphorGreen, "Roboto-Bold", EAlign::Far), extra,
        sequenceBounds().GetFromBottom(16.0f));
    }

    if (mDragging && mDragToken != syllabender::Token::Invalid) {
      const IRECT ghost(mPointerX - 29.0f, mPointerY - 14.0f, mPointerX + 29.0f, mPointerY + 14.0f);
      drawChip(graphics, ghost, mDragToken, kPhosphorGreen, false);
    }
  }

  void SetPhrase(const char* phrase) {
    mTokens.clear();
    std::string_view text(phrase ? phrase : "");
    std::size_t start = 0;
    for (std::size_t index = 0; index <= text.size(); ++index) {
      const bool separator = index == text.size() || text[index] == ',' ||
        std::isspace(static_cast<unsigned char>(text[index]));
      if (!separator) continue;
      if (index > start) {
        const auto token = syllabender::PhraseSequencer::parseToken(text.substr(start, index - start));
        if (token != syllabender::Token::Invalid)
          mTokens.push_back(token);
      }
      start = index + 1;
    }
    SetDirty(false);
  }

  void OnMouseDown(float x, float y, const IMouseMod&) override {
    if (!mPlugin.phraseModeSelected()) return;
    mPointerX = mPressX = x;
    mPointerY = mPressY = y;
    mDragging = false;
    mDragSource = -1;
    mDragToken = syllabender::Token::Invalid;

    const int sequenceIndex = hitSequence(x, y);
    if (sequenceIndex >= 0) {
      const auto chip = sequenceChip(sequenceIndex);
      if (x >= chip.R - 17.0f) {
        mTokens.erase(mTokens.begin() + sequenceIndex);
        commit();
        return;
      }
      mDragSource = sequenceIndex;
      mDragToken = mTokens[static_cast<std::size_t>(sequenceIndex)];
      return;
    }

    const int paletteIndex = hitPalette(x, y);
    if (paletteIndex >= 0) {
      mDragSource = kPaletteSource;
      mDragToken = static_cast<syllabender::Token>(paletteIndex);
    }
  }

  void OnMouseDrag(float x, float y, float, float, const IMouseMod&) override {
    if (mDragToken == syllabender::Token::Invalid) return;
    mPointerX = x;
    mPointerY = y;
    mDragging = mDragging || std::abs(x - mPressX) > 3.0f || std::abs(y - mPressY) > 3.0f;
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const IMouseMod&) override {
    if (mDragToken == syllabender::Token::Invalid) return;
    if (mDragSource == kPaletteSource) {
      if (!mDragging || sequenceBounds().Contains(x, y)) {
        const int insertion = insertionIndex(x, y);
        mTokens.insert(mTokens.begin() + insertion, mDragToken);
        commit();
      }
    } else if (mDragSource >= 0 && mDragging && sequenceBounds().Contains(x, y)) {
      int insertion = insertionIndex(x, y);
      const auto token = mTokens[static_cast<std::size_t>(mDragSource)];
      mTokens.erase(mTokens.begin() + mDragSource);
      if (insertion > mDragSource) --insertion;
      insertion = std::clamp(insertion, 0, static_cast<int>(mTokens.size()));
      mTokens.insert(mTokens.begin() + insertion, token);
      commit();
    }
    mDragging = false;
    mDragSource = -1;
    mDragToken = syllabender::Token::Invalid;
    SetDirty(false);
  }

private:
  static constexpr int kPaletteColumns = 7;
  static constexpr int kSequenceColumns = 7;
  static constexpr int kMaxVisibleTokens = 14;
  static constexpr int kPaletteSource = -2;

  IRECT paletteBounds() const { return mRECT.GetPadded(-13.0f).GetFromTop(60.0f); }
  IRECT sequenceBounds() const { return mRECT.GetPadded(-13.0f).GetReducedFromTop(64.0f); }

  IRECT paletteChip(int index) const {
    const auto area = paletteBounds().GetReducedFromTop(18.0f);
    const int row = index / kPaletteColumns;
    const int column = index % kPaletteColumns;
    return area.GetGridCell(row * kPaletteColumns + column, 2, kPaletteColumns).GetPadded(-3.0f);
  }

  IRECT sequenceChip(int index) const {
    const auto area = sequenceBounds().GetReducedFromTop(18.0f);
    const int row = index / kSequenceColumns;
    const int column = index % kSequenceColumns;
    return area.GetGridCell(row * kSequenceColumns + column, 2, kSequenceColumns).GetPadded(-3.0f);
  }

  int hitPalette(float x, float y) const {
    for (int index = 0; index < static_cast<int>(syllabender::kTokenNames.size()); ++index)
      if (paletteChip(index).Contains(x, y)) return index;
    return -1;
  }

  int hitSequence(float x, float y) const {
    const int visible = std::min<int>(static_cast<int>(mTokens.size()), kMaxVisibleTokens);
    for (int index = 0; index < visible; ++index)
      if (sequenceChip(index).Contains(x, y)) return index;
    return -1;
  }

  int insertionIndex(float x, float y) const {
    if (!sequenceBounds().Contains(x, y)) return static_cast<int>(mTokens.size());
    const auto area = sequenceBounds().GetReducedFromTop(18.0f);
    const float cellWidth = area.W() / static_cast<float>(kSequenceColumns);
    const float cellHeight = area.H() / 2.0f;
    const int column = std::clamp(static_cast<int>((x - area.L) / cellWidth), 0, kSequenceColumns - 1);
    const int row = std::clamp(static_cast<int>((y - area.T) / cellHeight), 0, 1);
    int result = row * kSequenceColumns + column;
    const float center = area.L + (static_cast<float>(column) + 0.5f) * cellWidth;
    if (x > center) ++result;
    return std::clamp(result, 0, static_cast<int>(mTokens.size()));
  }

  void drawChip(IGraphics& graphics, const IRECT& bounds, syllabender::Token token,
                const IColor& color, bool removable) const {
    graphics.FillRoundRect(color, bounds, 5.0f);
    graphics.DrawRoundRect(kPhosphorGreen, bounds, 5.0f, nullptr, 1.0f);
    IRECT label = bounds;
    if (removable) label.R -= 13.0f;
    const bool brightChip = color.G > 200;
    graphics.DrawText(IText(12.0f, brightChip ? kCRTBlack : kPhosphorGreen, "Roboto-Bold", EAlign::Center),
      syllabender::tokenName(token).data(), label);
    if (removable)
      graphics.DrawText(IText(10.0f, kPhosphorGreen, "Roboto-Bold", EAlign::Center), "x",
        IRECT(bounds.R - 17.0f, bounds.T, bounds.R, bounds.B));
  }

  void commit() {
    std::string phrase;
    for (const auto token : mTokens) {
      if (!phrase.empty()) phrase.push_back(' ');
      phrase.append(syllabender::tokenName(token));
    }
    mPlugin.setPhraseText(phrase.c_str());
    SetDirty(false);
  }

  SyllabenderPlugin& mPlugin;
  std::vector<syllabender::Token> mTokens;
  syllabender::Token mDragToken = syllabender::Token::Invalid;
  int mDragSource = -1;
  float mPressX = 0.0f;
  float mPressY = 0.0f;
  float mPointerX = 0.0f;
  float mPointerY = 0.0f;
  bool mDragging = false;
  bool mWasPowered = false;
  int mPowerFrame = 0;
  int mAnimationTick = 0;
};

class ResetButtonControl final : public IControl {
public:
  ResetButtonControl(const IRECT& bounds, SyllabenderPlugin& plugin)
  : IControl(bounds), mPlugin(plugin) {}

  void Draw(IGraphics& graphics) override {
    const bool darkSkin = mPlugin.darkSkinSelected();
    if (darkSkin) {
      const IRECT shadow = mRECT.GetTranslated(4.0f, 5.0f);
      graphics.FillRoundRect(IColor(170, 22, 35, 55), shadow, 11.0f);
    }
    graphics.FillRoundRect(darkSkin ? kSteelGrey : kDeepBlue, mRECT, 11.0f);
    const IRECT face = mRECT.GetPadded(-4.0f).GetTranslated(0.0f, mPressed ? 3.0f : 0.0f);
    graphics.FillRoundRect(mPressed ? kDeepBlue : kBrightRed, face, 8.0f);
    graphics.DrawRoundRect(kPureWhite, face, 8.0f, nullptr, 2.0f);
    graphics.DrawLine(IColor(150, 255, 255, 255), face.L + 8.0f, face.T + 4.0f,
      face.R - 8.0f, face.T + 4.0f, nullptr, 2.0f);
    graphics.DrawText(IText(13.0f, kPureWhite, "Roboto-Bold", EAlign::Center), "RESET", face);
  }

  void OnMouseDown(float, float, const IMouseMod&) override {
    mPressed = true;
    mPlugin.resetSequence();
    SetDirty(false);
  }

  void OnMouseUp(float, float, const IMouseMod&) override {
    mPressed = false;
    SetDirty(false);
  }

private:
  SyllabenderPlugin& mPlugin;
  bool mPressed = false;
};

} // namespace

SyllabenderPlugin::SyllabenderPlugin(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets)) {
  GetParam(kParamVoiceMode)->InitEnum("Voice Mode", 0, {"Ahh", "Lah", "Nya", "Scat", "Random", "Phrase"});
  GetParam(kParamPitchMode)->InitEnum("Pitch Mode", 0, {"Bend", "Snap"});
  GetParam(kParamSensitivity)->InitDouble("Tracking Sensitivity", 55.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamGate)->InitDouble("Input Gate", -38.0, -90.0, -18.0, 0.1, "dB");
  GetParam(kParamGlide)->InitDouble("Glide", 20.0, 0.0, 150.0, 0.1, "ms");
  GetParam(kParamFormant)->InitDouble("Formant Shift", 0.0, -12.0, 12.0, 0.01, "st");
  GetParam(kParamBrightness)->InitDouble("Brightness", 65.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamBreath)->InitDouble("Breath", 15.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamAttack)->InitDouble("Voice Attack", 8.0, 0.0, 80.0, 0.1, "ms");
  GetParam(kParamRelease)->InitDouble("Voice Release", 80.0, 20.0, 500.0, 0.1, "ms");
  GetParam(kParamDirect)->InitDouble("Direct", 0.0, 0.0, 100.0, 0.1, "%");
  GetParam(kParamVoiceLevel)->InitDouble("Voice Level", -3.0, -24.0, 6.0, 0.1, "dB");
  GetParam(kParamOutput)->InitDouble("Output", 0.0, -24.0, 6.0, 0.1, "dB");
  GetParam(kParamRestartOnPlay)->InitBool("Restart on Play", true);
  GetParam(kParamSkin)->InitBool("Dark Skin", false);

  mEngine.setPhrase(mPhraseText.Get());
  mEngine.setRandomSeed(mRandomSeed);
  if (!loadBundledVoice()) {
    mSelectedPackID.Set("builtin");
    mPackStatus.Set("Bright Singer unavailable — using Retro Robot");
  }

  MakePreset("Soft Ahh", 0, 0, 55., -38., 25., 0., 55., 10., 14., 100., 0., -5., 0., 1, 0);
  MakePreset("Bright Lah", 1, 0, 60., -38., 15., 2., 78., 12., 7., 80., 0., -3., 0., 1, 0);
  MakePreset("Nya Lead", 2, 1, 68., -36., 8., 4., 82., 8., 4., 65., 0., -2., 0., 1, 0);
  MakePreset("Scat Bot", 3, 0, 62., -38., 18., 1., 70., 18., 6., 75., 0., -3., 0., 1, 0);
  MakePreset("Random Friend", 4, 1, 65., -36., 5., 3., 75., 20., 5., 65., 0., -4., 0., 1, 0);
  MakePreset("Phrase Singer", 5, 0, 60., -38., 20., 0., 65., 15., 8., 90., 0., -3., 0., 1, 0);

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]() {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [&](IGraphics* graphics) {
    if (graphics->NControls())
      return;

    graphics->AttachCornerResizer(EUIResizerMode::Scale, true);
    graphics->AttachPanelBackground(kRoyalBlue);
    graphics->AttachTextEntryControl();
    graphics->AttachPopupMenuControl(IText(14.0f, kPureWhite, "Roboto-Regular"));
    graphics->EnableMouseOver(true);
    graphics->EnableTooltips(true);
    graphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    graphics->LoadFont("Roboto-Bold", ROBOTO_BOLD_FN);
    const IBitmap background = graphics->LoadBitmap(BACKGROUND_FN);
    const IBitmap darkBackground = graphics->LoadBitmap(BACKGROUND_DARK_FN);

    const IRECT bounds = graphics->GetBounds();
    graphics->AttachControl(new StompboxBackgroundControl(bounds, kParamSkin, background, darkBackground),
      kCtrlTagBackground);

    graphics->AttachControl(new ITextControl(IRECT(44.0f, 32.0f, 298.0f, 76.0f), "SYLLABENDER",
      IText(35.0f, IColor(190, 16, 47, 90), "Roboto-Bold", EAlign::Near)));
    graphics->AttachControl(new ITextControl(IRECT(42.0f, 30.0f, 296.0f, 74.0f), "SYLLABENDER",
      IText(35.0f, kDeepBlue, "Roboto-Bold", EAlign::Near)));
    graphics->AttachControl(new ITextControl(IRECT(39.0f, 27.0f, 293.0f, 71.0f), "SYLLABENDER",
      IText(35.0f, kPureWhite, "Roboto-Bold", EAlign::Near)));
    graphics->AttachControl(new TrackingDisplayControl(IRECT(302.0f, 27.0f, 528.0f, 81.0f), *this),
      kCtrlTagTracking);
    graphics->AttachControl(new SkinSliderControl(IRECT(676.0f, 26.0f, 760.0f, 56.0f), kParamSkin),
      kCtrlTagSkin);

    auto* modeKnob = new ModeKnobControl(IRECT(42.0f, 88.0f, 406.0f, 306.0f), kParamVoiceMode);
    modeKnob->SetValue(GetParam(kParamVoiceMode)->GetNormalized());
    graphics->AttachControl(modeKnob);
    graphics->AttachControl(new PhraseTokenControl(IRECT(31.0f, 314.0f, 552.0f, 455.0f),
      *this, mPhraseText.Get()), kCtrlTagPhrase);
    graphics->AttachControl(new ResetButtonControl(IRECT(224.0f, 461.0f, 359.0f, 495.0f), *this));
  };
#endif
}

syllabender::EngineParameters SyllabenderPlugin::currentParameters() const {
  syllabender::EngineParameters parameters;
  parameters.voiceMode = static_cast<syllabender::VoiceMode>(GetParam(kParamVoiceMode)->Int());
  // Snap remains in the parameter list for session compatibility, but the v1
  // performance surface and engine are deliberately Bend-only.
  parameters.pitchMode = syllabender::PitchMode::Bend;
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
    if (auto* background = graphics->GetControlWithTag(kCtrlTagBackground)) background->SetDirty(false);
    if (auto* tracking = graphics->GetControlWithTag(kCtrlTagTracking)) tracking->SetDirty(false);
    if (auto* phrase = graphics->GetControlWithTag(kCtrlTagPhrase)) phrase->SetDirty(false);
    if (auto* skin = graphics->GetControlWithTag(kCtrlTagSkin)) skin->SetDirty(false);
  }
#endif
}

#if IPLUG_EDITOR
void SyllabenderPlugin::OnUIOpen() {
  if (auto* graphics = GetUI()) {
    if (auto* control = graphics->GetControlWithTag(kCtrlTagPhrase))
      if (auto* phrase = control->As<PhraseTokenControl>())
        phrase->SetPhrase(mPhraseText.Get());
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
    if (auto* control = graphics->GetControlWithTag(kCtrlTagPhrase))
      if (auto* phrase = control->As<PhraseTokenControl>())
        phrase->SetPhrase(mPhraseText.Get());
#endif
}

void SyllabenderPlugin::resetSequence() {
  setPhraseText("la nya ah");
  mEngine.resetSequence();
}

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
}
