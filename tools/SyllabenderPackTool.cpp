#include "core/PhraseSequencer.h"
#include "core/ProceduralVoice.h"
#include "core/VoicePack.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

void writeU16(std::ofstream& stream, std::uint16_t value) {
  const char bytes[] = {static_cast<char>(value), static_cast<char>(value >> 8u)};
  stream.write(bytes, 2);
}

void writeU32(std::ofstream& stream, std::uint32_t value) {
  const char bytes[] = {static_cast<char>(value), static_cast<char>(value >> 8u),
                        static_cast<char>(value >> 16u), static_cast<char>(value >> 24u)};
  stream.write(bytes, 4);
}

bool writeWav(const std::filesystem::path& path, const std::vector<float>& samples, int sampleRate) {
  std::ofstream stream(path, std::ios::binary);
  if (!stream)
    return false;
  stream.write("RIFF", 4);
  writeU32(stream, 36u + static_cast<std::uint32_t>(samples.size() * 2u));
  stream.write("WAVEfmt ", 8);
  writeU32(stream, 16);
  writeU16(stream, 1);
  writeU16(stream, 1);
  writeU32(stream, static_cast<std::uint32_t>(sampleRate));
  writeU32(stream, static_cast<std::uint32_t>(sampleRate * 2));
  writeU16(stream, 2);
  writeU16(stream, 16);
  stream.write("data", 4);
  writeU32(stream, static_cast<std::uint32_t>(samples.size() * 2u));
  for (float sample : samples) {
    const double clamped = std::clamp(static_cast<double>(sample), -1.0, 1.0);
    writeU16(stream, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(clamped * 32767.0))));
  }
  return static_cast<bool>(stream);
}

int renderExample(const std::filesystem::path& packPath) {
  constexpr int sampleRate = 48000;
  constexpr int sampleCount = sampleRate;
  std::error_code error;
  std::filesystem::create_directories(packPath / "samples", error);
  if (error) {
    std::cerr << "Could not create example pack directory: " << error.message() << '\n';
    return 1;
  }

  syllabender::EngineParameters parameters;
  parameters.attackMs = 3.0;
  parameters.releaseMs = 120.0;
  parameters.brightness = 0.72;
  parameters.breath = 0.12;
  parameters.glideMs = 1.0;

  for (std::size_t index = 0; index < syllabender::kTokenNames.size(); ++index) {
    syllabender::ProceduralVoice voice;
    voice.prepare(sampleRate);
    voice.noteOn(static_cast<syllabender::Token>(index), 261.625565, 1.0);
    std::vector<float> samples(sampleCount);
    for (float& sample : samples)
      sample = static_cast<float>(voice.process(parameters) * 0.7);
    const auto output = packPath / "samples" / (std::string(syllabender::kTokenNames[index]) + ".wav");
    if (!writeWav(output, samples, sampleRate)) {
      std::cerr << "Could not write " << output << '\n';
      return 1;
    }
  }
  std::cout << "Rendered " << syllabender::kTokenNames.size() << " MIT-licensed procedural samples to " << packPath << '\n';
  return 0;
}

} // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::string(argv[1]) == "render-example")
    return renderExample(argv[2]);
  if (argc == 3 && std::string(argv[1]) == "validate") {
    const auto result = syllabender::VoicePackLoader::load(argv[2]);
    if (!result) {
      std::cerr << "Invalid pack: " << result.error << '\n';
      return 1;
    }
    std::cout << "Valid pack: " << result.pack->name << " " << result.pack->version << " (" << result.pack->id << ")\n";
    return 0;
  }
  std::cerr << "Usage:\n  syllabender_pack_tool validate PACK.syllabenderpack\n"
               "  syllabender_pack_tool render-example PACK.syllabenderpack\n";
  return 2;
}
