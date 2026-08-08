#include "core/PhraseSequencer.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace syllabender {

PhraseSequencer::PhraseSequencer() {
  setPhrase("la nya ah");
  setGroups({}, {});
}

Token PhraseSequencer::parseToken(std::string_view text) {
  for (std::size_t index = 0; index < kTokenNames.size(); ++index) {
    if (text.size() != kTokenNames[index].size())
      continue;
    bool equal = true;
    for (std::size_t character = 0; character < text.size(); ++character) {
      const auto lowered = static_cast<char>(std::tolower(static_cast<unsigned char>(text[character])));
      if (lowered != kTokenNames[index][character]) {
        equal = false;
        break;
      }
    }
    if (equal)
      return static_cast<Token>(index);
  }
  return Token::Invalid;
}

PhraseSequencer::ParseResult PhraseSequencer::setPhrase(std::string_view text) {
  ParseResult result;
  const int writeSlot = 1 - mActivePhrase.load(std::memory_order_acquire);
  std::size_t writeSize = 0;
  std::size_t start = 0;

  auto consume = [&](std::size_t end) {
    if (end <= start)
      return;
    const Token token = parseToken(text.substr(start, end - start));
    if (token == Token::Invalid) {
      ++result.invalidTokens;
      return;
    }
    if (writeSize >= kMaxPhraseTokens) {
      result.truncated = true;
      return;
    }
    mPhrase[writeSlot][writeSize++].store(token, std::memory_order_relaxed);
    ++result.validTokens;
  };

  for (std::size_t index = 0; index <= text.size(); ++index) {
    const bool separator = index == text.size() || std::isspace(static_cast<unsigned char>(text[index])) || text[index] == ',';
    if (!separator)
      continue;
    consume(index);
    start = index + 1;
  }

  if (writeSize == 0)
    mPhrase[writeSlot][writeSize++].store(Token::Ah, std::memory_order_relaxed);
  mPhraseSize[writeSlot].store(writeSize, std::memory_order_release);
  mActivePhrase.store(writeSlot, std::memory_order_release);
  reset();
  return result;
}

void PhraseSequencer::setSeed(std::uint32_t seed) {
  mSeed.store(seed == 0 ? 1u : seed, std::memory_order_relaxed);
  mRandomState.store(mSeed.load(std::memory_order_relaxed), std::memory_order_relaxed);
}

void PhraseSequencer::setGroups(const std::vector<Token>& scat, const std::vector<Token>& random) {
  static constexpr std::array<Token, 5> defaultScat = {Token::La, Token::Li, Token::Loo, Token::Ah, Token::Pa};
  const int slot = 1 - mActiveGroups.load(std::memory_order_acquire);
  mScatGroupSizes[slot] = 0;
  mRandomGroupSizes[slot] = 0;

  const auto copyValid = [](const auto& source, auto& destination, std::size_t& size) {
    for (const Token token : source) {
      if (token == Token::Invalid || size >= destination.size())
        continue;
      destination[size++] = token;
    }
  };
  if (scat.empty())
    copyValid(defaultScat, mScatGroups[slot], mScatGroupSizes[slot]);
  else
    copyValid(scat, mScatGroups[slot], mScatGroupSizes[slot]);

  if (random.empty()) {
    for (std::size_t index = 0; index < kTokenNames.size(); ++index)
      mRandomGroups[slot][mRandomGroupSizes[slot]++] = static_cast<Token>(index);
  } else {
    copyValid(random, mRandomGroups[slot], mRandomGroupSizes[slot]);
  }
  mActiveGroups.store(slot, std::memory_order_release);
}

void PhraseSequencer::reset() {
  mPosition.store(0, std::memory_order_relaxed);
  mRandomState.store(mSeed.load(std::memory_order_relaxed), std::memory_order_relaxed);
  mCurrent.store(static_cast<int>(Token::Ah), std::memory_order_relaxed);
}

std::uint32_t PhraseSequencer::nextRandom() {
  std::uint32_t value = mRandomState.load(std::memory_order_relaxed);
  value ^= value << 13u;
  value ^= value >> 17u;
  value ^= value << 5u;
  value = value == 0 ? 1u : value;
  mRandomState.store(value, std::memory_order_relaxed);
  return value;
}

Token PhraseSequencer::trigger(VoiceMode mode) {
  const int groupSlot = mActiveGroups.load(std::memory_order_acquire);
  switch (mode) {
    case VoiceMode::Ahh: mCurrent.store(static_cast<int>(Token::Ah), std::memory_order_relaxed); break;
    case VoiceMode::Lah: mCurrent.store(static_cast<int>(Token::La), std::memory_order_relaxed); break;
    case VoiceMode::Nya: mCurrent.store(static_cast<int>(Token::Nya), std::memory_order_relaxed); break;
    case VoiceMode::Scat: mCurrent.store(static_cast<int>(mScatGroups[groupSlot][nextRandom() % mScatGroupSizes[groupSlot]]), std::memory_order_relaxed); break;
    case VoiceMode::Random: mCurrent.store(static_cast<int>(mRandomGroups[groupSlot][nextRandom() % mRandomGroupSizes[groupSlot]]), std::memory_order_relaxed); break;
    case VoiceMode::Phrase:
      {
        const int slot = mActivePhrase.load(std::memory_order_acquire);
        const std::size_t size = mPhraseSize[slot].load(std::memory_order_acquire);
        const std::size_t position = mPosition.load(std::memory_order_relaxed) % size;
        mCurrent.store(static_cast<int>(mPhrase[slot][position].load(std::memory_order_relaxed)), std::memory_order_relaxed);
        mPosition.store((position + 1) % size, std::memory_order_relaxed);
      }
      break;
  }
  return static_cast<Token>(mCurrent.load(std::memory_order_relaxed));
}

} // namespace syllabender
