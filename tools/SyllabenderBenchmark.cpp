#include "core/SyllabenderEngine.h"
#include "core/VoicePack.h"

#include <array>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <filesystem>

int main() {
  constexpr double sampleRate = 48000.0;
  constexpr int blockSize = 64;
  constexpr int seconds = 30;
  constexpr int blocks = static_cast<int>(sampleRate * seconds) / blockSize;

  syllabender::SyllabenderEngine engine;
  engine.prepare(sampleRate, blockSize);
#ifdef SYLLABENDER_SOURCE_DIR
  const auto singer = syllabender::VoicePackLoader::load(
    std::filesystem::path(SYLLABENDER_SOURCE_DIR) / "examples" / "BrightSinger.syllabenderpack");
  if (!singer) {
    std::cerr << "Could not load Bright Singer benchmark pack: " << singer.error << '\n';
    return 2;
  }
  engine.setVoicePack(&*singer.pack);
#endif
  syllabender::EngineParameters parameters;
  parameters.voiceMode = syllabender::VoiceMode::Scat;
  parameters.sensitivity = 0.65;
  parameters.gateDb = -55.0;

  std::array<double, blockSize> input{};
  std::array<double, blockSize> output{};
  const double* inputs[] = {input.data()};
  double* outputs[] = {output.data()};
  double phase = 0.0;
  std::size_t sampleIndex = 0;

  const auto start = std::chrono::steady_clock::now();
  for (int block = 0; block < blocks; ++block) {
    for (double& sample : input) {
      const double time = sampleIndex++ / sampleRate;
      const double bend = 4.0 * std::sin(2.0 * 3.14159265358979323846 * 0.3 * time);
      const double frequency = 220.0 * std::pow(2.0, bend / 12.0);
      phase += 2.0 * 3.14159265358979323846 * frequency / sampleRate;
      const double pickEnvelope = 0.25 + 0.75 * std::exp(-std::fmod(time, 0.4) * 7.0);
      sample = pickEnvelope * (0.55 * std::sin(phase) + 0.12 * std::sin(phase * 2.0));
    }
    engine.process(inputs, outputs, 1, 1, blockSize, parameters);
  }
  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  const double realtimeMultiple = seconds / elapsed;
  const double singleCorePercent = elapsed / seconds * 100.0;
  std::cout << std::fixed << std::setprecision(2)
            << "Processed " << seconds << " seconds at 48 kHz / 64 samples in " << elapsed << " seconds\n"
            << "Voice path: Bright Singer recorded sample engine\n"
            << realtimeMultiple << "x real time; approximately " << singleCorePercent << "% of one CPU core\n";
  return singleCorePercent < 5.0 ? 0 : 1;
}
