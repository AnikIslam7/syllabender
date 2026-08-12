#include "core/VoicePack.h"
#include "core/PhraseSequencer.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <variant>

namespace syllabender {
namespace {

struct Json {
  using Object = std::map<std::string, Json>;
  using Array = std::vector<Json>;
  std::variant<std::nullptr_t, double, std::string, Object, Array, bool> value;

  const Json* get(std::string_view key) const {
    const auto* object = std::get_if<Object>(&value);
    if (!object)
      return nullptr;
    const auto found = object->find(std::string(key));
    return found == object->end() ? nullptr : &found->second;
  }
  const std::string* string() const { return std::get_if<std::string>(&value); }
  const double* number() const { return std::get_if<double>(&value); }
  const Object* object() const { return std::get_if<Object>(&value); }
  const Array* array() const { return std::get_if<Array>(&value); }
};

class JsonParser {
public:
  explicit JsonParser(std::string_view text) : mText(text) {}

  std::optional<Json> parse(std::string& error) {
    skipSpace();
    auto result = parseValue(error);
    skipSpace();
    if (result && mPosition != mText.size()) {
      error = "Unexpected data after JSON value";
      return std::nullopt;
    }
    return result;
  }

private:
  void skipSpace() {
    while (mPosition < mText.size() && std::isspace(static_cast<unsigned char>(mText[mPosition])))
      ++mPosition;
  }

  bool consume(char expected) {
    skipSpace();
    if (mPosition >= mText.size() || mText[mPosition] != expected)
      return false;
    ++mPosition;
    return true;
  }

  std::optional<std::string> parseString(std::string& error) {
    if (!consume('"')) {
      error = "Expected JSON string";
      return std::nullopt;
    }
    std::string result;
    while (mPosition < mText.size()) {
      const char character = mText[mPosition++];
      if (character == '"')
        return result;
      if (static_cast<unsigned char>(character) < 0x20) {
        error = "Control character in JSON string";
        return std::nullopt;
      }
      if (character != '\\') {
        result.push_back(character);
        continue;
      }
      if (mPosition >= mText.size()) {
        error = "Incomplete JSON escape";
        return std::nullopt;
      }
      const char escaped = mText[mPosition++];
      switch (escaped) {
        case '"': result.push_back('"'); break;
        case '\\': result.push_back('\\'); break;
        case '/': result.push_back('/'); break;
        case 'b': result.push_back('\b'); break;
        case 'f': result.push_back('\f'); break;
        case 'n': result.push_back('\n'); break;
        case 'r': result.push_back('\r'); break;
        case 't': result.push_back('\t'); break;
        default:
          error = "Unsupported JSON escape (use UTF-8 directly)";
          return std::nullopt;
      }
    }
    error = "Unterminated JSON string";
    return std::nullopt;
  }

  std::optional<Json> parseValue(std::string& error) {
    skipSpace();
    if (mPosition >= mText.size()) {
      error = "Unexpected end of JSON";
      return std::nullopt;
    }
    if (mText[mPosition] == '"') {
      auto string = parseString(error);
      if (!string) return std::nullopt;
      return Json{std::move(*string)};
    }
    if (mText[mPosition] == '{')
      return parseObject(error);
    if (mText[mPosition] == '[')
      return parseArray(error);
    if (mText.substr(mPosition, 4) == "true") {
      mPosition += 4;
      return Json{true};
    }
    if (mText.substr(mPosition, 5) == "false") {
      mPosition += 5;
      return Json{false};
    }
    if (mText.substr(mPosition, 4) == "null") {
      mPosition += 4;
      return Json{nullptr};
    }
    return parseNumber(error);
  }

  std::optional<Json> parseObject(std::string& error) {
    consume('{');
    Json::Object object;
    skipSpace();
    if (consume('}'))
      return Json{std::move(object)};
    while (true) {
      auto key = parseString(error);
      if (!key) return std::nullopt;
      if (!consume(':')) {
        error = "Expected ':' after JSON object key";
        return std::nullopt;
      }
      auto value = parseValue(error);
      if (!value) return std::nullopt;
      if (!object.emplace(*key, std::move(*value)).second) {
        error = "Duplicate JSON object key: " + *key;
        return std::nullopt;
      }
      if (consume('}'))
        return Json{std::move(object)};
      if (!consume(',')) {
        error = "Expected ',' in JSON object";
        return std::nullopt;
      }
    }
  }

  std::optional<Json> parseArray(std::string& error) {
    consume('[');
    Json::Array array;
    skipSpace();
    if (consume(']'))
      return Json{std::move(array)};
    while (true) {
      auto value = parseValue(error);
      if (!value) return std::nullopt;
      array.push_back(std::move(*value));
      if (consume(']'))
        return Json{std::move(array)};
      if (!consume(',')) {
        error = "Expected ',' in JSON array";
        return std::nullopt;
      }
    }
  }

  std::optional<Json> parseNumber(std::string& error) {
    const std::size_t start = mPosition;
    if (mText[mPosition] == '-') ++mPosition;
    while (mPosition < mText.size() && std::isdigit(static_cast<unsigned char>(mText[mPosition]))) ++mPosition;
    if (mPosition < mText.size() && mText[mPosition] == '.') {
      ++mPosition;
      while (mPosition < mText.size() && std::isdigit(static_cast<unsigned char>(mText[mPosition]))) ++mPosition;
    }
    if (mPosition == start || (mPosition == start + 1 && mText[start] == '-')) {
      error = "Expected JSON value";
      return std::nullopt;
    }
    try {
      return Json{std::stod(std::string(mText.substr(start, mPosition - start)))};
    } catch (...) {
      error = "Invalid JSON number";
      return std::nullopt;
    }
  }

  std::string_view mText;
  std::size_t mPosition = 0;
};

std::uint16_t readU16(const std::uint8_t* bytes) {
  return static_cast<std::uint16_t>(bytes[0] | (bytes[1] << 8u));
}

std::uint32_t readU32(const std::uint8_t* bytes) {
  return static_cast<std::uint32_t>(bytes[0] | (bytes[1] << 8u) | (bytes[2] << 16u) | (bytes[3] << 24u));
}

struct WavData {
  std::vector<float> samples;
  int sampleRate = 0;
};

std::optional<WavData> loadWav(const std::filesystem::path& path, std::string& error) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    error = "Unable to open WAV: " + path.filename().string();
    return std::nullopt;
  }
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(stream)), {});
  if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
    error = "Invalid RIFF/WAVE file: " + path.filename().string();
    return std::nullopt;
  }

  std::uint16_t format = 0;
  std::uint16_t channels = 0;
  std::uint16_t bits = 0;
  std::uint32_t sampleRate = 0;
  const std::uint8_t* audio = nullptr;
  std::size_t audioBytes = 0;
  std::size_t position = 12;
  while (position + 8 <= bytes.size()) {
    const std::uint32_t size = readU32(bytes.data() + position + 4);
    const std::size_t dataStart = position + 8;
    if (dataStart + size > bytes.size()) {
      error = "Truncated WAV chunk: " + path.filename().string();
      return std::nullopt;
    }
    if (std::memcmp(bytes.data() + position, "fmt ", 4) == 0 && size >= 16) {
      format = readU16(bytes.data() + dataStart);
      channels = readU16(bytes.data() + dataStart + 2);
      sampleRate = readU32(bytes.data() + dataStart + 4);
      bits = readU16(bytes.data() + dataStart + 14);
    } else if (std::memcmp(bytes.data() + position, "data", 4) == 0) {
      audio = bytes.data() + dataStart;
      audioBytes = size;
    }
    position = dataStart + size + (size & 1u);
  }

  if (channels != 1 || (sampleRate != 44100 && sampleRate != 48000) || !audio) {
    error = "WAV must be mono PCM at 44.1 or 48 kHz: " + path.filename().string();
    return std::nullopt;
  }
  if (!((format == 1 && (bits == 16 || bits == 24 || bits == 32)) || (format == 3 && bits == 32))) {
    error = "Unsupported WAV encoding: " + path.filename().string();
    return std::nullopt;
  }

  const std::size_t bytesPerSample = bits / 8;
  WavData result;
  result.sampleRate = static_cast<int>(sampleRate);
  result.samples.reserve(audioBytes / bytesPerSample);
  for (std::size_t offset = 0; offset + bytesPerSample <= audioBytes; offset += bytesPerSample) {
    float value = 0.0f;
    if (format == 3) {
      std::memcpy(&value, audio + offset, sizeof(float));
    } else if (bits == 16) {
      const auto integer = static_cast<std::int16_t>(readU16(audio + offset));
      value = static_cast<float>(integer / 32768.0);
    } else if (bits == 24) {
      std::int32_t integer = audio[offset] | (audio[offset + 1] << 8u) | (audio[offset + 2] << 16u);
      if (integer & 0x800000) integer |= ~0xFFFFFF;
      value = static_cast<float>(integer / 8388608.0);
    } else {
      const auto integer = static_cast<std::int32_t>(readU32(audio + offset));
      value = static_cast<float>(integer / 2147483648.0);
    }
    result.samples.push_back(value);
  }
  return result;
}

bool safeAssetPath(const std::filesystem::path& root, const std::string& relative, std::filesystem::path& output) {
  const std::filesystem::path supplied(relative);
  if (supplied.empty() || supplied.is_absolute())
    return false;
  for (const auto& component : supplied) {
    if (component == "..")
      return false;
  }
  std::error_code error;
  output = std::filesystem::weakly_canonical(root / supplied, error);
  const auto canonicalRoot = std::filesystem::weakly_canonical(root, error);
  if (error)
    return false;
  const auto relativeBack = std::filesystem::relative(output, canonicalRoot, error);
  return !error && !relativeBack.empty() && *relativeBack.begin() != ".." && std::filesystem::is_regular_file(output);
}

const std::string* requiredString(const Json& object, std::string_view key, std::string& error) {
  const Json* value = object.get(key);
  if (!value || !value->string()) {
    error = "Missing string field: " + std::string(key);
    return nullptr;
  }
  return value->string();
}

std::vector<Token> parseGroup(const Json* groups, std::string_view name) {
  std::vector<Token> result;
  const Json* group = groups ? groups->get(name) : nullptr;
  if (!group || !group->array())
    return result;
  for (const auto& entry : *group->array()) {
    if (!entry.string()) continue;
    const Token token = PhraseSequencer::parseToken(*entry.string());
    if (token != Token::Invalid)
      result.push_back(token);
  }
  return result;
}

std::size_t findUsefulAttackStart(const std::vector<float>& attack, int sampleRate) {
  if (attack.empty() || sampleRate <= 0)
    return 0;

  double peak = 0.0;
  for (const float sample : attack)
    peak = std::max(peak, std::abs(static_cast<double>(sample)));
  if (peak < 1.0e-7)
    return 0;

  // Recorded/generated voice attacks may contain tens of milliseconds of
  // near-silence. Find the first 2 ms window with useful (-40 dBFS relative
  // to this attack's peak) energy, retaining 12 ms of consonant pre-roll.
  const std::size_t window = std::max<std::size_t>(1, static_cast<std::size_t>(0.002 * sampleRate));
  const std::size_t preRoll = static_cast<std::size_t>(0.012 * sampleRate);
  if (attack.size() <= window)
    return 0;

  const double thresholdSquared = peak * peak * 1.0e-4;
  double energy = 0.0;
  for (std::size_t index = 0; index < window; ++index)
    energy += static_cast<double>(attack[index]) * attack[index];

  for (std::size_t start = 0; start + window <= attack.size(); ++start) {
    if (energy / static_cast<double>(window) >= thresholdSquared)
      return start > preRoll ? start - preRoll : 0;
    if (start + window < attack.size()) {
      energy -= static_cast<double>(attack[start]) * attack[start];
      energy += static_cast<double>(attack[start + window]) * attack[start + window];
    }
  }
  return 0;
}

std::optional<VoiceSample> loadVoiceSample(const Json& json, const std::filesystem::path& bundlePath,
                                           const std::string& label, std::string& error) {
  const std::string* sustainName = requiredString(json, "sustain", error);
  const Json* rootNote = json.get("root_note");
  const Json* loopStart = json.get("loop_start");
  const Json* loopEnd = json.get("loop_end");
  if (!sustainName || !rootNote || !rootNote->number() || !loopStart || !loopStart->number() ||
      !loopEnd || !loopEnd->number()) {
    error = "Voice zone requires sustain, root_note, loop_start, and loop_end: " + label;
    return std::nullopt;
  }

  std::filesystem::path sustainPath;
  if (!safeAssetPath(bundlePath, *sustainName, sustainPath)) {
    error = "Unsafe or missing sustain path for voice zone: " + label;
    return std::nullopt;
  }
  auto sustain = loadWav(sustainPath, error);
  if (!sustain)
    return std::nullopt;

  VoiceSample sample;
  sample.sustain = std::move(sustain->samples);
  sample.sampleRate = sustain->sampleRate;
  sample.rootMidi = static_cast<int>(*rootNote->number());
  sample.loopStart = static_cast<std::size_t>(std::max(0.0, *loopStart->number()));
  sample.loopEnd = static_cast<std::size_t>(std::max(0.0, *loopEnd->number()));
  if (const Json* gain = json.get("gain_db"); gain && gain->number())
    sample.gainDb = *gain->number();
  if (sample.rootMidi < 0 || sample.rootMidi > 127 || sample.loopStart >= sample.loopEnd ||
      sample.loopEnd > sample.sustain.size()) {
    error = "Invalid root note or loop bounds for voice zone: " + label;
    return std::nullopt;
  }

  if (const Json* attackName = json.get("attack"); attackName && attackName->string()) {
    std::filesystem::path attackPath;
    if (!safeAssetPath(bundlePath, *attackName->string(), attackPath)) {
      error = "Unsafe or missing attack path for voice zone: " + label;
      return std::nullopt;
    }
    auto attack = loadWav(attackPath, error);
    if (!attack || attack->sampleRate != sample.sampleRate) {
      if (error.empty()) error = "Attack and sustain sample rates must match";
      return std::nullopt;
    }
    sample.attack = std::move(attack->samples);
    sample.attackStart = findUsefulAttackStart(sample.attack, sample.sampleRate);
  }
  return sample;
}

} // namespace

const VoiceSample* VoicePack::sample(Token token) const {
  const auto index = static_cast<std::size_t>(token);
  return index < tokens.size() && tokens[index] && !tokens[index]->zones.empty()
    ? &tokens[index]->zones.front() : nullptr;
}

const VoiceSample* VoicePack::sample(Token token, double frequencyHz) const {
  const auto index = static_cast<std::size_t>(token);
  if (index >= tokens.size() || !tokens[index] || tokens[index]->zones.empty())
    return nullptr;
  const double targetMidi = 69.0 + 12.0 * std::log2(std::max(1.0, frequencyHz) / 440.0);
  const auto closest = std::min_element(tokens[index]->zones.begin(), tokens[index]->zones.end(),
    [&](const VoiceSample& first, const VoiceSample& second) {
      return std::abs(first.rootMidi - targetMidi) < std::abs(second.rootMidi - targetMidi);
    });
  return &*closest;
}

VoiceZoneBlend VoicePack::zoneBlend(Token token, double frequencyHz) const {
  const auto index = static_cast<std::size_t>(token);
  if (index >= tokens.size() || !tokens[index] || tokens[index]->zones.empty())
    return {};
  const auto& zones = tokens[index]->zones;
  if (zones.size() == 1)
    return {&zones.front(), nullptr, 0.0};

  const double targetMidi = 69.0 + 12.0 * std::log2(std::max(1.0, frequencyHz) / 440.0);
  const auto upper = std::lower_bound(zones.begin(), zones.end(), targetMidi,
    [](const VoiceSample& zone, double midi) { return zone.rootMidi < midi; });
  if (upper == zones.begin())
    return {&zones.front(), nullptr, 0.0};
  if (upper == zones.end())
    return {&zones.back(), nullptr, 0.0};

  const auto lower = std::prev(upper);
  const double span = static_cast<double>(upper->rootMidi - lower->rootMidi);
  double mix = std::clamp((targetMidi - lower->rootMidi) / std::max(1.0, span), 0.0, 1.0);
  mix = mix * mix * (3.0 - 2.0 * mix);
  return {&*lower, &*upper, mix};
}

VoicePackLoader::Result VoicePackLoader::load(const std::filesystem::path& bundlePath) {
  Result result;
  std::error_code filesystemError;
  if (bundlePath.extension() != ".syllabenderpack" || !std::filesystem::is_directory(bundlePath)) {
    result.error = "Voice pack must be a .syllabenderpack directory";
    return result;
  }

  std::uintmax_t totalBytes = 0;
  for (std::filesystem::recursive_directory_iterator iterator(bundlePath, filesystemError), end; iterator != end && !filesystemError; iterator.increment(filesystemError)) {
    if (iterator->is_symlink()) {
      result.error = "Voice packs may not contain symbolic links";
      return result;
    }
    if (iterator->is_regular_file()) {
      totalBytes += iterator->file_size();
      if (totalBytes > kMaximumPackBytes) {
        result.error = "Voice pack exceeds 128 MB";
        return result;
      }
    }
  }
  if (filesystemError) {
    result.error = "Unable to inspect voice pack";
    return result;
  }

  const auto manifestPath = bundlePath / "manifest.json";
  std::ifstream manifestStream(manifestPath, std::ios::binary);
  if (!manifestStream) {
    result.error = "manifest.json is missing";
    return result;
  }
  std::string manifest((std::istreambuf_iterator<char>(manifestStream)), {});
  if (manifest.size() > 1024u * 1024u) {
    result.error = "manifest.json exceeds 1 MB";
    return result;
  }

  std::string parseError;
  auto json = JsonParser(manifest).parse(parseError);
  if (!json || !json->object()) {
    result.error = "Invalid manifest: " + parseError;
    return result;
  }
  const Json* schema = json->get("schema_version");
  if (!schema || !schema->number() || *schema->number() != 1.0) {
    result.error = "Unsupported or missing schema_version";
    return result;
  }

  VoicePack pack;
  const std::string* id = requiredString(*json, "id", result.error);
  const std::string* name = requiredString(*json, "name", result.error);
  const std::string* version = requiredString(*json, "version", result.error);
  const std::string* author = requiredString(*json, "author", result.error);
  const std::string* license = requiredString(*json, "license", result.error);
  if (!id || !name || !version || !author || !license)
    return result;
  if (id->find('.') == std::string::npos || id->find('/') != std::string::npos || id->find('\\') != std::string::npos) {
    result.error = "Voice pack id must be a reverse-DNS identifier";
    return result;
  }
  pack.id = *id;
  pack.name = *name;
  pack.version = *version;
  pack.author = *author;
  pack.license = *license;

  const Json* tokens = json->get("tokens");
  if (!tokens || !tokens->object() || tokens->object()->empty()) {
    result.error = "tokens must be a non-empty object";
    return result;
  }
  for (const auto& [tokenNameText, tokenJson] : *tokens->object()) {
    const Token token = PhraseSequencer::parseToken(tokenNameText);
    if (token == Token::Invalid || !tokenJson.object()) {
      result.error = "Unknown token or invalid token object: " + tokenNameText;
      return result;
    }
    VoiceToken voiceToken;
    if (const Json* zones = tokenJson.get("zones"); zones) {
      if (!zones->array() || zones->array()->empty() || zones->array()->size() > 16) {
        result.error = "zones must contain 1 to 16 voice-zone objects: " + tokenNameText;
        return result;
      }
      std::array<bool, 128> roots{};
      for (std::size_t zoneIndex = 0; zoneIndex < zones->array()->size(); ++zoneIndex) {
        const Json& zoneJson = (*zones->array())[zoneIndex];
        if (!zoneJson.object()) {
          result.error = "Invalid voice-zone object: " + tokenNameText;
          return result;
        }
        auto sample = loadVoiceSample(zoneJson, bundlePath,
          tokenNameText + " zone " + std::to_string(zoneIndex), result.error);
        if (!sample)
          return result;
        if (roots[static_cast<std::size_t>(sample->rootMidi)]) {
          result.error = "Duplicate root note in voice zones: " + tokenNameText;
          return result;
        }
        roots[static_cast<std::size_t>(sample->rootMidi)] = true;
        voiceToken.zones.push_back(std::move(*sample));
      }
    } else {
      auto sample = loadVoiceSample(tokenJson, bundlePath, tokenNameText, result.error);
      if (!sample)
        return result;
      voiceToken.zones.push_back(std::move(*sample));
    }
    std::sort(voiceToken.zones.begin(), voiceToken.zones.end(),
              [](const VoiceSample& first, const VoiceSample& second) { return first.rootMidi < second.rootMidi; });
    pack.tokens[static_cast<std::size_t>(token)] = std::move(voiceToken);
  }

  const Json* groups = json->get("groups");
  pack.scatGroup = parseGroup(groups, "scat");
  pack.randomGroup = parseGroup(groups, "random");
  result.pack = std::move(pack);
  return result;
}

} // namespace syllabender
