#include "signalsmith-stretch.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

std::uint16_t readU16(const std::uint8_t* bytes) {
  return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8u));
}

std::uint32_t readU32(const std::uint8_t* bytes) {
  return static_cast<std::uint32_t>(bytes[0] | (bytes[1] << 8u) | (bytes[2] << 16u) | (bytes[3] << 24u));
}

void writeU16(std::ofstream& stream, std::uint16_t value) {
  const std::uint8_t bytes[] = {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8u)};
  stream.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

void writeU32(std::ofstream& stream, std::uint32_t value) {
  const std::uint8_t bytes[] = {static_cast<std::uint8_t>(value), static_cast<std::uint8_t>(value >> 8u),
                                static_cast<std::uint8_t>(value >> 16u), static_cast<std::uint8_t>(value >> 24u)};
  stream.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
}

bool readMonoWav(const std::string& path, std::vector<float>& samples, int& sampleRate) {
  std::ifstream stream(path, std::ios::binary);
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)), {});
  if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
      std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
    return false;
  std::uint16_t format = 0;
  std::uint16_t channels = 0;
  std::uint16_t bits = 0;
  const std::uint8_t* audio = nullptr;
  std::size_t audioBytes = 0;
  for (std::size_t position = 12; position + 8 <= bytes.size();) {
    const std::uint32_t size = readU32(bytes.data() + position + 4);
    const std::size_t start = position + 8;
    if (start + size > bytes.size())
      return false;
    if (std::memcmp(bytes.data() + position, "fmt ", 4) == 0 && size >= 16) {
      format = readU16(bytes.data() + start);
      channels = readU16(bytes.data() + start + 2);
      sampleRate = static_cast<int>(readU32(bytes.data() + start + 4));
      bits = readU16(bytes.data() + start + 14);
    } else if (std::memcmp(bytes.data() + position, "data", 4) == 0) {
      audio = bytes.data() + start;
      audioBytes = size;
    }
    position = start + size + (size & 1u);
  }
  if (!audio || channels != 1 || format != 1 || (bits != 16 && bits != 24 && bits != 32))
    return false;
  const std::size_t width = bits / 8;
  samples.resize(audioBytes / width);
  for (std::size_t index = 0; index < samples.size(); ++index) {
    const auto* value = audio + index * width;
    if (bits == 16) {
      samples[index] = static_cast<std::int16_t>(readU16(value)) / 32768.0f;
    } else if (bits == 24) {
      std::int32_t integer = value[0] | (value[1] << 8u) | (value[2] << 16u);
      if (integer & 0x800000) integer |= ~0xFFFFFF;
      samples[index] = integer / 8388608.0f;
    } else {
      samples[index] = static_cast<std::int32_t>(readU32(value)) / 2147483648.0f;
    }
  }
  return sampleRate >= 8000;
}

bool writeMonoPcm24(const std::string& path, const std::vector<float>& samples, int sampleRate) {
  std::ofstream stream(path, std::ios::binary);
  if (!stream)
    return false;
  const auto dataBytes = static_cast<std::uint32_t>(samples.size() * 3);
  stream.write("RIFF", 4);
  writeU32(stream, 36 + dataBytes);
  stream.write("WAVEfmt ", 8);
  writeU32(stream, 16);
  writeU16(stream, 1);
  writeU16(stream, 1);
  writeU32(stream, static_cast<std::uint32_t>(sampleRate));
  writeU32(stream, static_cast<std::uint32_t>(sampleRate * 3));
  writeU16(stream, 3);
  writeU16(stream, 24);
  stream.write("data", 4);
  writeU32(stream, dataBytes);
  for (const float sample : samples) {
    const auto integer = static_cast<std::int32_t>(std::llround(std::clamp(sample, -1.0f, 1.0f) * 8388607.0f));
    const std::uint32_t packed = static_cast<std::uint32_t>(integer) & 0xFFFFFFu;
    const std::uint8_t bytes[] = {static_cast<std::uint8_t>(packed), static_cast<std::uint8_t>(packed >> 8u),
                                  static_cast<std::uint8_t>(packed >> 16u)};
    stream.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
  }
  return static_cast<bool>(stream);
}

} // namespace

int main(int argc, char** argv) {
  if (argc != 6) {
    std::cerr << "Usage: syllabender_voice_zone_tool input.wav output.wav pitch-semitones formant-semitones source-f0-hz\n";
    return 2;
  }
  std::vector<float> input;
  int sampleRate = 0;
  if (!readMonoWav(argv[1], input, sampleRate)) {
    std::cerr << "Unable to read mono PCM WAV: " << argv[1] << '\n';
    return 2;
  }
  const float pitchSemitones = std::stof(argv[3]);
  const float formantSemitones = std::stof(argv[4]);
  const float sourceF0 = std::stof(argv[5]);

  signalsmith::stretch::SignalsmithStretch<float> stretch(0);
  stretch.presetDefault(1, static_cast<float>(sampleRate));
  stretch.setTransposeSemitones(pitchSemitones, 8000.0f / sampleRate);
  stretch.setFormantSemitones(formantSemitones, true);
  stretch.setFormantBase(sourceF0 / sampleRate);

  const int tail = stretch.inputLatency() + stretch.outputLatency();
  std::vector<float> padded = input;
  padded.resize(input.size() + static_cast<std::size_t>(tail), 0.0f);
  std::vector<float> rendered(padded.size(), 0.0f);
  float* inputChannels[] = {padded.data()};
  float* outputChannels[] = {rendered.data()};
  stretch.process(inputChannels, static_cast<int>(padded.size()), outputChannels, static_cast<int>(rendered.size()));

  const std::size_t delay = static_cast<std::size_t>(stretch.outputLatency());
  std::vector<float> aligned(input.size(), 0.0f);
  for (std::size_t index = 0; index < aligned.size() && index + delay < rendered.size(); ++index)
    aligned[index] = rendered[index + delay];
  if (!writeMonoPcm24(argv[2], aligned, sampleRate)) {
    std::cerr << "Unable to write WAV: " << argv[2] << '\n';
    return 2;
  }
  return 0;
}
