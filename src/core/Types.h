#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace syllabender {

constexpr double kMinPitchHz = 82.406889;
constexpr double kMaxPitchHz = 1318.510228;
constexpr std::size_t kMaxPhraseTokens = 256;

enum class VoiceMode : int {
  Ahh = 0,
  Lah,
  Nya,
  Scat,
  Random,
  Phrase,
};

enum class PitchMode : int { Bend = 0, Snap = 1 };

enum class Token : std::uint8_t {
  Ah = 0,
  Eh,
  Ee,
  Oh,
  Oo,
  La,
  Li,
  Loo,
  Na,
  Nya,
  Ma,
  Pa,
  Ya,
  Invalid,
};

inline constexpr std::array<std::string_view, 13> kTokenNames = {
  "ah", "eh", "ee", "oh", "oo", "la", "li", "loo", "na", "nya", "ma", "pa", "ya"
};

inline constexpr std::string_view tokenName(Token token) {
  const auto index = static_cast<std::size_t>(token);
  return index < kTokenNames.size() ? kTokenNames[index] : std::string_view{"invalid"};
}

struct EngineParameters {
  VoiceMode voiceMode = VoiceMode::Ahh;
  PitchMode pitchMode = PitchMode::Bend;
  double sensitivity = 0.55;
  double gateDb = -38.0;
  double glideMs = 20.0;
  double formantSemitones = 0.0;
  double brightness = 0.65;
  double breath = 0.15;
  double attackMs = 8.0;
  double releaseMs = 260.0;
  double directLevel = 0.0;
  double voiceLevelDb = -3.0;
  double outputLevelDb = 0.0;
};

struct TrackingSnapshot {
  double frequencyHz = 0.0;
  double voiceFrequencyHz = 0.0;
  double confidence = 0.0;
  double inputLevel = 0.0;
  double cents = 0.0;
  bool voiced = false;
  bool overload = false;
  Token token = Token::Ah;
};

inline double dbToGain(double db) { return db <= -90.0 ? 0.0 : std::pow(10.0, db / 20.0); }

} // namespace syllabender
