#pragma once

#include "core/Types.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace syllabender {

class PhraseSequencer {
public:
  struct ParseResult {
    std::size_t validTokens = 0;
    std::size_t invalidTokens = 0;
    bool truncated = false;
  };

  PhraseSequencer();

  ParseResult setPhrase(std::string_view text);
  void setSeed(std::uint32_t seed);
  void setGroups(const std::vector<Token>& scat, const std::vector<Token>& random);
  void reset();
  Token trigger(VoiceMode mode);

  std::size_t phraseSize() const {
    return mPhraseSize[mActivePhrase.load(std::memory_order_acquire)].load(std::memory_order_acquire);
  }
  std::size_t position() const { return mPosition.load(std::memory_order_relaxed); }
  Token currentToken() const { return static_cast<Token>(mCurrent.load(std::memory_order_relaxed)); }

  static Token parseToken(std::string_view text);

private:
  std::uint32_t nextRandom();

  std::array<std::array<std::atomic<Token>, kMaxPhraseTokens>, 2> mPhrase{};
  std::array<std::atomic<std::size_t>, 2> mPhraseSize{};
  std::atomic<int> mActivePhrase{0};
  std::atomic<std::size_t> mPosition{0};
  std::atomic<std::uint32_t> mSeed{0x51A6B3D2u};
  std::atomic<std::uint32_t> mRandomState{0x51A6B3D2u};
  std::atomic<int> mCurrent{static_cast<int>(Token::Ah)};
  std::array<std::array<Token, kTokenNames.size()>, 2> mScatGroups{};
  std::array<std::array<Token, kTokenNames.size()>, 2> mRandomGroups{};
  std::array<std::size_t, 2> mScatGroupSizes{0, 0};
  std::array<std::size_t, 2> mRandomGroupSizes{0, 0};
  std::atomic<int> mActiveGroups{0};
};

} // namespace syllabender
