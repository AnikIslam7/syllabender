#pragma once

#include "core/Types.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace syllabender {

struct VoiceSample {
  std::vector<float> attack;
  std::vector<float> sustain;
  int sampleRate = 0;
  int rootMidi = 60;
  std::size_t loopStart = 0;
  std::size_t loopEnd = 0;
  double gainDb = 0.0;
  // Positive-going glottal-cycle candidates, prepared off the audio thread.
  std::vector<std::size_t> pitchMarks;
};

struct VoicePack {
  std::string id;
  std::string name;
  std::string version;
  std::string author;
  std::string license;
  std::array<std::optional<VoiceSample>, kTokenNames.size()> tokens;
  std::vector<Token> scatGroup;
  std::vector<Token> randomGroup;

  const VoiceSample* sample(Token token) const;
};

class VoicePackLoader {
public:
  struct Result {
    std::optional<VoicePack> pack;
    std::string error;
    explicit operator bool() const { return pack.has_value(); }
  };

  static Result load(const std::filesystem::path& bundlePath);
  static constexpr std::uintmax_t kMaximumPackBytes = 128u * 1024u * 1024u;
};

} // namespace syllabender
