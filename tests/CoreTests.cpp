#include "core/OnsetDetector.h"
#include "core/PhraseSequencer.h"
#include "core/PitchTracker.h"
#include "core/ProceduralVoice.h"
#include "core/SampleVoice.h"
#include "core/SyllabenderEngine.h"
#include "core/VoicePack.h"

#include <cmath>
#include <atomic>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <new>
#include <string>
#include <vector>

std::atomic<bool> gTrackAllocations{false};
std::atomic<std::size_t> gAllocationCount{0};

void* operator new(std::size_t size) {
  if (gTrackAllocations.load(std::memory_order_relaxed))
    gAllocationCount.fetch_add(1, std::memory_order_relaxed);
  if (void* memory = std::malloc(size))
    return memory;
  throw std::bad_alloc();
}

void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
  if (condition)
    return;
  ++failures;
  std::cerr << "FAIL: " << message << '\n';
}

double centsBetween(double actual, double expected) {
  return 1200.0 * std::log2(actual / expected);
}

double estimateFrequencyNear(const std::vector<double>& samples, double expected, double sampleRate) {
  const int first = static_cast<int>(samples.size() / 2);
  const int lowLag = std::max(2, static_cast<int>(std::floor(sampleRate / (expected * 1.08))));
  const int highLag = std::min(first - 1, static_cast<int>(std::ceil(sampleRate / (expected * 0.92))));
  double bestCorrelation = -1.0;
  int bestLag = lowLag;
  std::vector<double> correlations(static_cast<std::size_t>(highLag - lowLag + 1));
  for (int lag = lowLag; lag <= highLag; ++lag) {
    double product = 0.0;
    double firstEnergy = 0.0;
    double secondEnergy = 0.0;
    for (int index = first + lag; index < static_cast<int>(samples.size()); ++index) {
      product += samples[index] * samples[index - lag];
      firstEnergy += samples[index] * samples[index];
      secondEnergy += samples[index - lag] * samples[index - lag];
    }
    const double correlation = product / std::sqrt(firstEnergy * secondEnergy + 1.0e-20);
    correlations[static_cast<std::size_t>(lag - lowLag)] = correlation;
    if (correlation > bestCorrelation) {
      bestCorrelation = correlation;
      bestLag = lag;
    }
  }
  double refinedLag = static_cast<double>(bestLag);
  if (bestLag > lowLag && bestLag < highLag) {
    const double left = correlations[static_cast<std::size_t>(bestLag - lowLag - 1)];
    const double center = correlations[static_cast<std::size_t>(bestLag - lowLag)];
    const double right = correlations[static_cast<std::size_t>(bestLag - lowLag + 1)];
    const double curvature = left - 2.0 * center + right;
    if (std::abs(curvature) > 1.0e-12)
      refinedLag += 0.5 * (left - right) / curvature;
  }
  return sampleRate / refinedLag;
}

void appendU16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8u));
}

void appendU32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8u));
  bytes.push_back(static_cast<std::uint8_t>(value >> 16u));
  bytes.push_back(static_cast<std::uint8_t>(value >> 24u));
}

void appendTag(std::vector<std::uint8_t>& bytes, const char* tag) {
  for (int index = 0; index < 4; ++index)
    bytes.push_back(static_cast<std::uint8_t>(tag[index]));
}

void writeTestWav(const std::filesystem::path& path) {
  constexpr int sampleRate = 44100;
  constexpr int sampleCount = 4096;
  std::vector<std::uint8_t> bytes;
  appendTag(bytes, "RIFF");
  appendU32(bytes, 36 + sampleCount * 2);
  appendTag(bytes, "WAVE");
  appendTag(bytes, "fmt ");
  appendU32(bytes, 16);
  appendU16(bytes, 1);
  appendU16(bytes, 1);
  appendU32(bytes, sampleRate);
  appendU32(bytes, sampleRate * 2);
  appendU16(bytes, 2);
  appendU16(bytes, 16);
  appendTag(bytes, "data");
  appendU32(bytes, sampleCount * 2);
  for (int index = 0; index < sampleCount; ++index) {
    const double phase = 2.0 * 3.14159265358979323846 * 261.625565 * index / sampleRate;
    appendU16(bytes, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::sin(phase) * 12000.0)));
  }
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void testPitch(double frequency, double sampleRate = 48000.0) {
  syllabender::PitchTracker tracker;
  tracker.prepare(sampleRate);
  syllabender::PitchTracker::Result latest;
  for (int index = 0; index < static_cast<int>(sampleRate); ++index) {
    const double sample = 0.6 * std::sin(2.0 * 3.14159265358979323846 * frequency * index / sampleRate);
    const auto result = tracker.process(sample);
    if (result.updated)
      latest = result;
  }
  check(latest.confidence > 0.80, "pitch confidence for " + std::to_string(frequency));
  check(std::abs(centsBetween(latest.frequencyHz, frequency)) <= 25.0,
        "pitch accuracy for " + std::to_string(frequency) + ", got " + std::to_string(latest.frequencyHz));
}

void testOnsetDetector() {
  syllabender::OnsetDetector detector;
  detector.prepare(48000.0);
  int onsetCount = 0;
  for (int index = 0; index < 24000; ++index) {
    double sample = 0.0;
    if ((index >= 1000 && index < 5000) || (index >= 10000 && index < 14000))
      sample = 0.65 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * index / 48000.0);
    if (detector.process(sample, 0.7, -55.0))
      ++onsetCount;
  }
  check(onsetCount == 2, "onset detector retriggers two separated picks exactly once");
}

void testPhraseSequencer() {
  syllabender::PhraseSequencer sequencer;
  const auto parsed = sequencer.setPhrase("LA, nya nope ah");
  check(parsed.validTokens == 3, "phrase parser accepts supported tokens");
  check(parsed.invalidTokens == 1, "phrase parser reports unsupported tokens");
  check(sequencer.trigger(syllabender::VoiceMode::Phrase) == syllabender::Token::La, "phrase begins with la");
  check(sequencer.trigger(syllabender::VoiceMode::Phrase) == syllabender::Token::Nya, "phrase advances to nya");
  check(sequencer.trigger(syllabender::VoiceMode::Phrase) == syllabender::Token::Ah, "phrase advances to ah");
  check(sequencer.trigger(syllabender::VoiceMode::Phrase) == syllabender::Token::La, "phrase loops");

  sequencer.setSeed(1234);
  sequencer.reset();
  const auto first = sequencer.trigger(syllabender::VoiceMode::Scat);
  sequencer.reset();
  check(first == sequencer.trigger(syllabender::VoiceMode::Scat), "random modes are deterministic after reset");

  std::string longPhrase;
  for (int index = 0; index < 300; ++index)
    longPhrase += "la ";
  const auto limited = sequencer.setPhrase(longPhrase);
  check(limited.validTokens == syllabender::kMaxPhraseTokens, "phrase is limited to 256 playable tokens");
  check(limited.truncated, "phrase parser reports truncation");
}

void testVoicePack() {
  const auto root = std::filesystem::temp_directory_path() / "syllabender-core-tests.syllabenderpack";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "samples");
  writeTestWav(root / "samples" / "ah.wav");

  const std::string manifest = R"JSON({
    "schema_version": 1,
    "id": "io.github.anikislam7.examplebot",
    "name": "Example Bot",
    "version": "1.0.0",
    "author": "AnikIslam7",
    "license": "MIT",
    "tokens": {
      "ah": {
        "attack": "samples/ah.wav",
        "sustain": "samples/ah.wav",
        "root_note": 60,
        "loop_start": 512,
        "loop_end": 3500,
        "gain_db": -3
      }
    },
    "groups": { "scat": ["ah"], "random": ["ah"] }
  })JSON";
  {
    std::ofstream stream(root / "manifest.json");
    stream << manifest;
  }

  const auto loaded = syllabender::VoicePackLoader::load(root);
  check(static_cast<bool>(loaded), "valid voice pack loads: " + loaded.error);
  if (loaded) {
    check(loaded.pack->id == "io.github.anikislam7.examplebot", "voice pack metadata loads");
    check(loaded.pack->sample(syllabender::Token::Ah) != nullptr, "voice pack token loads");
    syllabender::SampleVoice voice;
    syllabender::EngineParameters parameters;
    voice.prepare(48000.0);
    voice.setPack(&*loaded.pack);
    voice.noteOn(syllabender::Token::Ah, 261.625565, 1.0);
    double energy = 0.0;
    double maximumJump = 0.0;
    double previous = 0.0;
    bool finite = true;
    for (int index = 0; index < 48000; ++index) {
      const double sample = voice.process(parameters);
      finite = finite && std::isfinite(sample);
      if (index > 12000) energy += sample * sample;
      maximumJump = std::max(maximumJump, std::abs(sample - previous));
      previous = sample;
    }
    check(finite, "sample voice output remains finite");
    check(energy > 0.01, "sample voice sustains after its attack sample");
    check(maximumJump < 0.8, "attack and sustain transitions remain bounded");
  }

  const std::string hostile = R"JSON({
    "schema_version": 1,
    "id": "io.github.hostile.pack",
    "name": "Hostile",
    "version": "1.0.0",
    "author": "Nobody",
    "license": "MIT",
    "tokens": { "ah": { "sustain": "../escape.wav", "root_note": 60, "loop_start": 0, "loop_end": 2 } }
  })JSON";
  {
    std::ofstream stream(root / "manifest.json");
    stream << hostile;
  }
  check(!syllabender::VoicePackLoader::load(root), "voice pack rejects traversal path");

  const std::string duplicateZones = R"JSON({
    "schema_version": 1,
    "id": "io.github.duplicate.zones",
    "name": "Duplicate Zones",
    "version": "1.0.0",
    "author": "Nobody",
    "license": "MIT",
    "tokens": { "ah": { "zones": [
      { "sustain": "samples/ah.wav", "root_note": 60, "loop_start": 512, "loop_end": 3500 },
      { "sustain": "samples/ah.wav", "root_note": 60, "loop_start": 512, "loop_end": 3500 }
    ] } }
  })JSON";
  {
    std::ofstream stream(root / "manifest.json");
    stream << duplicateZones;
  }
  check(!syllabender::VoicePackLoader::load(root), "voice pack rejects duplicate pitch-zone roots");
  std::filesystem::remove_all(root);
}

void testEngineProducesVoice() {
  syllabender::SyllabenderEngine engine;
  engine.prepare(48000.0, 64);
  syllabender::EngineParameters parameters;
  parameters.voiceMode = syllabender::VoiceMode::Ahh;
  parameters.gateDb = -60.0;
  parameters.sensitivity = 0.8;

  std::vector<double> input(48000);
  std::vector<double> output(48000);
  for (int index = 0; index < 48000; ++index) {
    const double envelope = std::min(1.0, index / 64.0);
    input[index] = envelope * 0.7 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * index / 48000.0);
  }
  const double* inputs[] = {input.data()};
  double* outputs[] = {output.data()};
  gAllocationCount.store(0, std::memory_order_relaxed);
  gTrackAllocations.store(true, std::memory_order_release);
  engine.process(inputs, outputs, 1, 1, static_cast<int>(input.size()), parameters);
  gTrackAllocations.store(false, std::memory_order_release);
  check(gAllocationCount.load(std::memory_order_relaxed) == 0, "render callback performs no heap allocations");

  double energy = 0.0;
  for (int index = 4800; index < 24000; ++index)
    energy += output[index] * output[index];
  check(energy > 0.01, "engine produces procedural voice from pitched input");
  const auto snapshot = engine.snapshot();
  check(std::abs(centsBetween(snapshot.frequencyHz, 220.0)) < 25.0, "engine exposes detected pitch");
}

void testEngineLatencyAndLegato() {
  constexpr double sampleRate = 48000.0;
  syllabender::SyllabenderEngine engine;
  engine.prepare(sampleRate, 64);
  engine.setPhrase("la nya");
  syllabender::EngineParameters parameters;
  parameters.voiceMode = syllabender::VoiceMode::Phrase;
  parameters.gateDb = -60.0;
  parameters.sensitivity = 0.8;
  parameters.attackMs = 0.0;

  auto render = [&](int frames, auto sampleForFrame) {
    std::vector<double> input(frames);
    std::vector<double> output(frames);
    for (int index = 0; index < frames; ++index)
      input[index] = sampleForFrame(index);
    const double* inputs[] = {input.data()};
    double* outputs[] = {output.data()};
    engine.process(inputs, outputs, 1, 1, frames, parameters);
    return output;
  };

  const auto first = render(6000, [&](int index) {
    const double ramp = std::min(1.0, index / 64.0);
    return ramp * 0.7 * std::sin(2.0 * 3.14159265358979323846 * 110.0 * index / sampleRate);
  });
  auto firstAudible = std::find_if(first.begin(), first.end(), [](double sample) { return std::abs(sample) > 1.0e-7; });
  const double latencyMs = 1000.0 * std::distance(first.begin(), firstAudible) / sampleRate;
  check(firstAudible != first.end() && latencyMs <= 35.0,
        "A2 first output is within 35 ms (measured " + std::to_string(latencyMs) + " ms)");
  check(engine.snapshot().token == syllabender::Token::La, "first phrase pick selects la");

  double phase = 0.0;
  render(12000, [&](int index) {
    const double frequency = 110.0 + 18.0 * index / 12000.0;
    phase += 2.0 * 3.14159265358979323846 * frequency / sampleRate;
    return 0.7 * std::sin(phase);
  });
  check(engine.snapshot().token == syllabender::Token::La, "legato bend does not advance the phrase");

  render(6000, [](int) { return 0.0; });
  render(6000, [&](int index) {
    const double ramp = std::min(1.0, index / 64.0);
    return ramp * 0.7 * std::sin(2.0 * 3.14159265358979323846 * 110.0 * index / sampleRate);
  });
  check(engine.snapshot().token == syllabender::Token::Nya, "a repeated picked pitch advances the phrase");

  syllabender::SyllabenderEngine lowEngine;
  lowEngine.prepare(sampleRate, 64);
  std::vector<double> lowInput(8000);
  std::vector<double> lowOutput(8000);
  for (int index = 0; index < static_cast<int>(lowInput.size()); ++index) {
    const double ramp = std::min(1.0, index / 64.0);
    lowInput[index] = ramp * 0.7 * std::sin(2.0 * 3.14159265358979323846 * syllabender::kMinPitchHz * index / sampleRate);
  }
  const double* lowInputs[] = {lowInput.data()};
  double* lowOutputs[] = {lowOutput.data()};
  lowEngine.process(lowInputs, lowOutputs, 1, 1, static_cast<int>(lowInput.size()), parameters);
  const auto lowAudible = std::find_if(lowOutput.begin(), lowOutput.end(), [](double sample) { return std::abs(sample) > 1.0e-7; });
  const double lowLatencyMs = 1000.0 * std::distance(lowOutput.begin(), lowAudible) / sampleRate;
  check(lowAudible != lowOutput.end() && lowLatencyMs <= 45.0,
        "E2 first output is within 45 ms (measured " + std::to_string(lowLatencyMs) + " ms)");
}

void testEngineSustainAndRelease() {
  constexpr double sampleRate = 48000.0;
  syllabender::SyllabenderEngine engine;
  engine.prepare(sampleRate, 64);
  syllabender::EngineParameters parameters;
  parameters.gateDb = -38.0;
  parameters.sensitivity = 0.8;
  parameters.attackMs = 0.0;
  parameters.releaseMs = 80.0;

  double phase = 0.0;
  auto render = [&](int frames, double amplitude) {
    std::vector<double> input(frames);
    std::vector<double> output(frames);
    for (int index = 0; index < frames; ++index) {
      phase += 2.0 * 3.14159265358979323846 * 220.0 / sampleRate;
      input[index] = amplitude * std::sin(phase);
    }
    const double* inputs[] = {input.data()};
    double* outputs[] = {output.data()};
    engine.process(inputs, outputs, 1, 1, frames, parameters);
    double peak = 0.0;
    for (const double sample : output)
      peak = std::max(peak, std::abs(sample));
    return peak;
  };

  render(12000, 0.7);
  check(engine.snapshot().voiced, "voice remains active while the guitar note is sustained");
  render(24000, 0.004);
  check(engine.snapshot().voiced,
        "a reliably tracked guitar tail sustains below the stricter onset gate");
  render(3000, 0.0);
  check(engine.snapshot().voiced, "short level decay does not chop the end of a note");
  render(5000, 0.0);
  check(!engine.snapshot().voiced, "voice gate follows the end of the guitar note without a 300 ms hold");
  render(5000, 0.0);
  const double settledPeak = render(4000, 0.0);
  check(settledPeak < 1.0e-3, "80 ms voice release reaches silence instead of ringing for a second");
}

void testRapidConnectedRepicks() {
  constexpr double sampleRate = 48000.0;
  constexpr int noteFrames = 2880; // 60 ms per picked note.
  syllabender::SyllabenderEngine engine;
  engine.prepare(sampleRate, 64);
  engine.setPhrase("la nya ah eh");
  syllabender::EngineParameters parameters;
  parameters.voiceMode = syllabender::VoiceMode::Phrase;
  parameters.gateDb = -38.0;
  parameters.sensitivity = 0.55;
  parameters.attackMs = 0.0;

  double phase = 0.0;
  const std::array<double, 4> frequencies = {196.0, 196.0, 220.0, 246.941651};
  const std::array<syllabender::Token, 4> tokens = {
    syllabender::Token::La, syllabender::Token::Nya,
    syllabender::Token::Ah, syllabender::Token::Eh
  };
  for (std::size_t note = 0; note < frequencies.size(); ++note) {
    std::vector<double> input(noteFrames), output(noteFrames);
    for (int index = 0; index < noteFrames; ++index) {
      phase += 2.0 * 3.14159265358979323846 * frequencies[note] / sampleRate;
      const double pickAccent = 0.18 * std::exp(-index / 260.0);
      input[index] = (0.34 + pickAccent) * std::sin(phase);
    }
    const double* inputs[] = {input.data()};
    double* outputs[] = {output.data()};
    engine.process(inputs, outputs, 1, 1, noteFrames, parameters);
    check(engine.snapshot().token == tokens[note],
          "a connected 60 ms repick advances immediately to token " +
            std::string(syllabender::tokenName(tokens[note])));
  }

  syllabender::SyllabenderEngine legatoEngine;
  legatoEngine.prepare(sampleRate, 64);
  legatoEngine.setPhrase("la nya");
  phase = 0.0;
  auto renderLegato = [&](double frequency, bool picked) {
    std::vector<double> input(noteFrames), output(noteFrames);
    for (int index = 0; index < noteFrames; ++index) {
      phase += 2.0 * 3.14159265358979323846 * frequency / sampleRate;
      const double accent = picked ? 0.18 * std::exp(-index / 260.0) : 0.0;
      input[index] = (0.34 + accent) * std::sin(phase);
    }
    const double* inputs[] = {input.data()};
    double* outputs[] = {output.data()};
    legatoEngine.process(inputs, outputs, 1, 1, noteFrames, parameters);
  };
  renderLegato(196.0, true);
  renderLegato(246.941651, false);
  check(legatoEngine.snapshot().token == syllabender::Token::La,
        "an unpicked legato pitch jump does not advance the phrase");
}

void testPickedNoteWindowResetAndPitchStability() {
  constexpr double sampleRate = 48000.0;
  syllabender::SyllabenderEngine engine;
  engine.prepare(sampleRate, 64);
  engine.setPhrase("la nya");
  syllabender::EngineParameters parameters;
  parameters.voiceMode = syllabender::VoiceMode::Phrase;
  parameters.gateDb = -38.0;
  parameters.sensitivity = 1.0;
  parameters.attackMs = 0.0;
  parameters.glideMs = 0.0;

  double phase220 = 0.0;
  double phase440 = 0.0;
  double phase660 = 0.0;
  auto renderBlock = [&](int frames, auto sampleForFrame) {
    std::vector<double> input(frames);
    std::vector<double> output(frames);
    for (int index = 0; index < frames; ++index)
      input[index] = sampleForFrame(index);
    const double* inputs[] = {input.data()};
    double* outputs[] = {output.data()};
    engine.process(inputs, outputs, 1, 1, frames, parameters);
  };

  renderBlock(12000, [&](int index) {
    phase220 += 2.0 * 3.14159265358979323846 * 220.0 / sampleRate;
    return std::min(1.0, index / 96.0) * 0.42 * std::sin(phase220);
  });
  check(engine.snapshot().voiced && std::abs(centsBetween(engine.snapshot().voiceFrequencyHz, 220.0)) < 25.0,
        "first picked note settles at its fundamental");

  double worstCents = 0.0;
  for (int block = 0; block < 500; ++block) {
    renderBlock(64, [&](int) {
      phase220 += 2.0 * 3.14159265358979323846 * 220.0 / sampleRate;
      phase440 += 2.0 * 3.14159265358979323846 * 440.0 / sampleRate;
      phase660 += 2.0 * 3.14159265358979323846 * 660.0 / sampleRate;
      const double harmonicMix = 0.30 + 0.24 * std::sin(2.0 * 3.14159265358979323846 * block / 500.0);
      return 0.24 * std::sin(phase220) + harmonicMix * std::sin(phase440) + 0.12 * std::sin(phase660);
    });
    if (engine.snapshot().voiced)
      worstCents = std::max(worstCents, std::abs(centsBetween(engine.snapshot().voiceFrequencyHz, 220.0)));
  }
  check(worstCents < 80.0, "changing guitar harmonics do not create octave jumps");

  double phase330 = 0.0;
  int retriggerFrame = -1;
  for (int index = 0; index < 10000; ++index) {
    phase330 += 2.0 * 3.14159265358979323846 * 330.0 / sampleRate;
    const double pickAccent = 0.42 * std::exp(-index / 500.0);
    const double input = (0.38 + pickAccent) * std::sin(phase330);
    double output = 0.0;
    const double* inputs[] = {&input};
    double* outputs[] = {&output};
    engine.process(inputs, outputs, 1, 1, 1, parameters);
    if (retriggerFrame < 0 && engine.snapshot().token == syllabender::Token::Nya)
      retriggerFrame = index;
  }
  check(engine.snapshot().token == syllabender::Token::Nya,
        "a new pick advances the phrase without resetting the continuous tracker");
  check(retriggerFrame >= 0 && retriggerFrame <= 480,
        "a connected picked note retriggers within 10 ms (measured " +
          std::to_string(1000.0 * retriggerFrame / sampleRate) + " ms)");
  check(std::abs(centsBetween(engine.snapshot().voiceFrequencyHz, 330.0)) < 25.0,
        "a hot-retriggered picked note settles onto its new pitch");
}

void testSilenceAndPickNoiseRejection() {
  constexpr double sampleRate = 48000.0;
  syllabender::EngineParameters parameters;
  parameters.gateDb = -38.0;
  parameters.sensitivity = 0.55;

  auto render = [&](syllabender::SyllabenderEngine& engine, int frames, auto sampleForFrame) {
    std::vector<double> input(frames);
    std::vector<double> output(frames);
    for (int index = 0; index < frames; ++index)
      input[index] = sampleForFrame(index);
    const double* inputs[] = {input.data()};
    double* outputs[] = {output.data()};
    engine.process(inputs, outputs, 1, 1, frames, parameters);
    double energy = 0.0;
    for (const double sample : output)
      energy += sample * sample;
    return energy;
  };

  syllabender::SyllabenderEngine silentEngine;
  silentEngine.prepare(sampleRate, 64);
  std::uint32_t noiseState = 0x12345678u;
  const double noiseEnergy = render(silentEngine, 48000, [&](int) {
    noiseState = noiseState * 1664525u + 1013904223u;
    return (static_cast<double>(noiseState >> 8u) / 8388608.0 - 1.0) * 0.006;
  });
  check(!silentEngine.snapshot().voiced && noiseEnergy < 1.0e-12,
        "pickup noise below the default gate produces no voice");

  syllabender::SyllabenderEngine transientEngine;
  transientEngine.prepare(sampleRate, 64);
  noiseState = 0x87654321u;
  const double transientEnergy = render(transientEngine, 24000, [&](int index) {
    if (index >= 1000)
      return 0.0;
    noiseState = noiseState * 1664525u + 1013904223u;
    const double noise = static_cast<double>(noiseState >> 8u) / 8388608.0 - 1.0;
    return noise * 0.75 * std::exp(-index / 180.0);
  });
  check(!transientEngine.snapshot().voiced && transientEnergy < 1.0e-12,
        "an unpitched pick transient is not mistaken for a sung note");

  syllabender::SyllabenderEngine pickedNoteEngine;
  pickedNoteEngine.prepare(sampleRate, 64);
  noiseState = 0x31415926u;
  render(pickedNoteEngine, 24000, [&](int index) {
    noiseState = noiseState * 1664525u + 1013904223u;
    const double pick = index < 900
      ? (static_cast<double>(noiseState >> 8u) / 8388608.0 - 1.0) * 0.65 * std::exp(-index / 180.0)
      : 0.0;
    const double noteEnvelope = index < 500 ? index / 500.0 : 1.0;
    return pick + noteEnvelope * 0.55 * std::sin(2.0 * 3.14159265358979323846 * 220.0 * index / sampleRate);
  });
  check(pickedNoteEngine.snapshot().voiced &&
        std::abs(centsBetween(pickedNoteEngine.snapshot().voiceFrequencyHz, 220.0)) < 25.0,
        "a noisy pick waits for and then follows the stable guitar fundamental");
}

void testRecordedSingerEngine() {
#ifdef SYLLABENDER_SOURCE_DIR
  const auto loaded = syllabender::VoicePackLoader::load(
    std::filesystem::path(SYLLABENDER_SOURCE_DIR) / "examples" / "BrightSinger.syllabenderpack");
  check(static_cast<bool>(loaded), "bundled recorded singer loads for engine test: " + loaded.error);
  if (!loaded)
    return;
  check(loaded.pack->sample(syllabender::Token::Ah, 82.406889)->rootMidi == 40 &&
        loaded.pack->sample(syllabender::Token::Ah, 261.625565)->rootMidi == 56 &&
        loaded.pack->sample(syllabender::Token::Ah, 1318.510228)->rootMidi == 88,
        "recorded singer selects the nearest hidden pitch zone across E2-E6");
  const auto b3Blend = loaded.pack->zoneBlend(syllabender::Token::Ah, 246.941651);
  const auto d4Blend = loaded.pack->zoneBlend(syllabender::Token::Ah, 293.664768);
  check(b3Blend.lower && b3Blend.upper && d4Blend.lower && d4Blend.upper &&
        b3Blend.lower->rootMidi == 56 && b3Blend.upper->rootMidi == 64 &&
        d4Blend.lower->rootMidi == 56 && d4Blend.upper->rootMidi == 64 &&
        b3Blend.upperMix < d4Blend.upperMix,
        "B3 and D4 crossfade through the same adjacent zones instead of hard-switching timbre");

  syllabender::SyllabenderEngine engine;
  engine.prepare(48000.0, 64);
  engine.setVoicePack(&*loaded.pack);
  syllabender::EngineParameters parameters;
  parameters.voiceMode = syllabender::VoiceMode::Nya;
  parameters.gateDb = -60.0;
  parameters.sensitivity = 0.8;

  std::vector<double> input(48000);
  std::vector<double> output(48000);
  for (int index = 0; index < 48000; ++index) {
    const double envelope = std::min(1.0, index / 64.0);
    input[index] = envelope * 0.7 * std::sin(2.0 * 3.14159265358979323846 * 110.0 * index / 48000.0);
  }
  const double* inputs[] = {input.data()};
  double* outputs[] = {output.data()};
  gAllocationCount.store(0, std::memory_order_relaxed);
  gTrackAllocations.store(true, std::memory_order_release);
  engine.process(inputs, outputs, 1, 1, static_cast<int>(input.size()), parameters);
  gTrackAllocations.store(false, std::memory_order_release);
  check(gAllocationCount.load(std::memory_order_relaxed) == 0,
        "recorded singer render performs no heap allocations");
  double energy = 0.0;
  for (int index = 12000; index < 44000; ++index)
    energy += output[index] * output[index];
  check(energy > 0.01, "recorded singer produces sustained output");
  check(engine.snapshot().token == syllabender::Token::Nya, "recorded singer selects the requested syllable");
  const auto firstUseful = std::find_if(output.begin(), output.end(), [](double sample) {
    return std::abs(sample) > 1.0e-4;
  });
  const double recordedLatencyMs = 1000.0 * std::distance(output.begin(), firstUseful) / 48000.0;
  check(firstUseful != output.end() && recordedLatencyMs <= 55.0,
        "recorded singer first useful output is within 55 ms (measured " +
          std::to_string(recordedLatencyMs) + " ms)");

  const std::array<double, 8> ascending = {196.0, 246.941651, 311.126984, 369.994423,
                                           391.995436, 415.304698, 493.883301, 622.253967};
  double previousVoicePitch = 0.0;
  for (const double expected : ascending) {
    syllabender::SyllabenderEngine sweepEngine;
    sweepEngine.prepare(48000.0, 64);
    sweepEngine.setVoicePack(&*loaded.pack);
    std::vector<double> sweepInput(14000);
    std::vector<double> sweepOutput(14000);
    for (int index = 0; index < static_cast<int>(sweepInput.size()); ++index) {
      const double envelope = std::min(1.0, index / 64.0);
      sweepInput[index] = envelope * 0.7 * std::sin(2.0 * 3.14159265358979323846 * expected * index / 48000.0);
    }
    const double* sweepInputs[] = {sweepInput.data()};
    double* sweepOutputs[] = {sweepOutput.data()};
    sweepEngine.process(sweepInputs, sweepOutputs, 1, 1, static_cast<int>(sweepInput.size()), parameters);
    const double actual = sweepEngine.snapshot().voiceFrequencyHz;
    check(actual > previousVoicePitch,
          "recorded voice pitch is strictly monotonic at " + std::to_string(expected) + " Hz");
    check(std::abs(centsBetween(actual, expected)) <= 25.0,
          "recorded voice preserves guitar register at " + std::to_string(expected) + " Hz");
    previousVoicePitch = actual;
  }

  for (const double expected : {110.0, 220.0, 440.0, 880.0}) {
    syllabender::SampleVoice voice;
    voice.prepare(48000.0);
    voice.setPack(&*loaded.pack);
    voice.noteOn(syllabender::Token::Ah, expected, 1.0);
    parameters.attackMs = 0.0;
    parameters.glideMs = 0.0;
    std::vector<double> rendered(48000);
    for (double& sample : rendered)
      sample = voice.process(parameters);
    const double measured = estimateFrequencyNear(rendered, expected, 48000.0);
    check(std::abs(centsBetween(measured, expected)) <= 45.0,
          "zoned singer renders " + std::to_string(expected) + " Hz, got " + std::to_string(measured));
  }
#endif
}

} // namespace

int main() {
  testPitch(82.406889);
  testPitch(110.0);
  testPitch(220.0);
  testPitch(440.0);
  testPitch(880.0);
  testPitch(1318.510228);
  testPitch(220.0, 44100.0);
  testPitch(220.0, 96000.0);
  testOnsetDetector();
  testPhraseSequencer();
  testVoicePack();
  testEngineProducesVoice();
  testEngineLatencyAndLegato();
  testEngineSustainAndRelease();
  testRapidConnectedRepicks();
  testPickedNoteWindowResetAndPitchStability();
  testSilenceAndPickNoiseRejection();
  testRecordedSingerEngine();

  if (failures == 0) {
    std::cout << "All Syllabender core tests passed.\n";
    return 0;
  }
  std::cerr << failures << " test(s) failed.\n";
  return 1;
}
