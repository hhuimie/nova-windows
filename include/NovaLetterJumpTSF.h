#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace nova::tsf {

enum LetterJumpModifier : unsigned {
  kNoModifier = 0,
  kControl = 1,
  kAlt = 2,
  kShift = 4,
  kWindows = 8,
  kAltGr = 16,
};

inline bool LetterJumpLower(wchar_t c) {
  return c >= L'a' && c <= L'z';
}

inline bool LetterJumpNumber(std::wstring_view text, std::size_t limit,
                             std::size_t& value) {
  if (text.empty()) return false;
  std::size_t parsed = 0;
  for (const wchar_t c : text) {
    if (c < L'0' || c > L'9' || parsed > limit / 10 ||
        (parsed == limit / 10 && static_cast<std::size_t>(c - L'0') > limit % 10))
      return false;
    parsed = parsed * 10 + static_cast<std::size_t>(c - L'0');
  }
  value = parsed;
  return true;
}

struct LetterJumpCandidateSets {
  std::array<bool, 26> any{};
  std::array<bool, 26> initials{};

  const std::array<bool, 26>& forMode(unsigned mode) const {
    return mode == 0 ? any : initials;
  }
};

inline LetterJumpCandidateSets LetterJumpCandidateLetters(
    std::wstring_view tree, std::wstring_view input, std::wstring_view raw,
    std::wstring_view map_text) {
  LetterJumpCandidateSets letters{};
  if (input.empty()) return letters;

  // No processor mapping means the raw text is the internal input itself.
  const bool mapped = !raw.empty();
  if (!mapped) raw = input;
  std::vector<std::size_t> mapping;
  if (mapped) {
    std::size_t start = 0;
    do {
      const std::size_t comma = map_text.find(L',', start);
      std::size_t position = 0;
      if (!LetterJumpNumber(map_text.substr(
                                start, comma == map_text.npos ? comma : comma - start),
                            raw.size(), position) ||
          (!mapping.empty() && position < mapping.back()))
        return letters;
      mapping.push_back(position);
      if (comma == map_text.npos) break;
      start = comma + 1;
    } while (mapping.size() <= input.size() + 1);
    if (mapping.size() != input.size() + 1 || mapping.front() != 0 ||
        raw.find_first_not_of(L'\'', mapping.back()) != raw.npos)
      return letters;
  } else {
    mapping.resize(input.size() + 1);
    for (std::size_t i = 0; i < mapping.size(); ++i) mapping[i] = i;
  }

  struct Syllable {
    std::size_t begin;
    std::size_t end;
  };
  std::vector<Syllable> syllables;
  for (std::size_t begin = 0; begin < input.size();) {
    if (!LetterJumpLower(input[begin])) {
      ++begin;
      continue;
    }
    std::size_t end = begin + 1;
    if (end < input.size() &&
        (LetterJumpLower(input[end]) || input[end] == L'V')) {
      ++end;
      for (int aux = 0; aux < 2 && end < input.size() &&
                              input[end] >= L'A' && input[end] <= L'Z';
           ++aux, ++end) {}
    }
    syllables.push_back({begin, end});
    begin = end;
  }

  for (std::size_t line = 0; line < tree.size();) {
    const std::size_t end = tree.find(L'\n', line);
    auto row = tree.substr(line, end == tree.npos ? tree.size() - line
                                                  : end - line);
    line = end == tree.npos ? tree.size() : end + 1;
    if (!row.empty() && row.back() == L'\r') row.remove_suffix(1);
    if (row.empty()) return {};
    const std::size_t tab1 = row.find(L'\t');
    const std::size_t tab2 = tab1 == row.npos ? row.npos : row.find(L'\t', tab1 + 1);
    const std::size_t tab3 = tab2 == row.npos ? row.npos : row.find(L'\t', tab2 + 1);
    const std::size_t tab4 = tab3 == row.npos ? row.npos : row.find(L'\t', tab3 + 1);
    if (tab1 == row.npos || tab2 == row.npos || tab3 == row.npos ||
        tab4 == row.npos || tab4 + 1 > row.size())
      return {};
    std::size_t from = 0, to = 0;
    if (!LetterJumpNumber(row.substr(tab1 + 1, tab2 - tab1 - 1), input.size(), from) ||
        !LetterJumpNumber(row.substr(tab2 + 1, tab3 - tab2 - 1), input.size(), to) ||
        from > to || row.substr(tab3 + 1, tab4 - tab3 - 1).empty())
      return {};
    if (row.substr(0, tab1).find(L't') != row.npos || tab4 + 1 == row.size() ||
        row[tab4 + 1] == L'\t')
      continue;
    // Restrict raw letters to this candidate's mapped half-open range.
    for (std::size_t at = mapping[from]; at < mapping[to]; ++at)
      if (LetterJumpLower(raw[at]))
        letters.any[static_cast<std::size_t>(raw[at] - L'a')] = true;
    for (const auto syllable : syllables) {
      if (syllable.begin < from || syllable.end > to) continue;
      std::size_t initial = mapping[syllable.begin];
      const std::size_t raw_end = mapping[syllable.end];
      while (initial < raw_end && raw[initial] == L'\'') ++initial;
      if (initial < raw_end && LetterJumpLower(raw[initial]))
        letters.initials[static_cast<std::size_t>(raw[initial] - L'a')] = true;
    }
  }
  return letters;
}

inline std::array<bool, 26> LetterJumpCandidateInitials(
    std::wstring_view tree, std::wstring_view input, std::wstring_view raw,
    std::wstring_view map_text) {
  return LetterJumpCandidateLetters(tree, input, raw, map_text).initials;
}

inline bool ExactLetterJumpModifier(unsigned configured, unsigned physical) {
  return (configured == kControl || configured == kAlt ||
          configured == (kControl | kAlt)) &&
         physical == configured;
}

inline bool CanDispatchPreservedLetterJump(bool owned, bool authorized,
                                            unsigned ownerModifier,
                                            unsigned physicalModifier) {
  return owned && authorized &&
         ExactLetterJumpModifier(ownerModifier, physicalModifier);
}

// Pair callback phases by scan/extended identity, never repeat count or time.
// Preserved has no event id, so P-only repeat boundaries are unobservable.
class LetterJumpDispatch {
 public:
  enum class Phase { Test, Real, Preserved };
  bool claim(unsigned letter, Phase phase, std::uint32_t keyInfo = 0,
             unsigned modifier = 0) {
    Event& event = events_[letter];
    // shortcut: P has no event id; pair one P with a T/R cycle, then treat P as a new repeat.
    // Repeated same-phase bit30 probes are indistinguishable from real repeats.
    const bool keyboardPhase = phase != Phase::Preserved;
    if (event.active) {
      if (event.modifier != modifier)
        return false;
      if (keyboardPhase && event.hasKeyInfo &&
          !SameKey(event.keyInfo, keyInfo))
        return false;
      if (phase == Phase::Preserved) {
        if (!event.preserved) {
          event.preserved = true;
          return false;
        }
      } else if (!event.hasKeyInfo || SameKey(event.keyInfo, keyInfo)) {
        const bool seen = phase == Phase::Test ? event.test : event.real;
        if (!seen) {
          event.test |= phase == Phase::Test;
          event.real |= phase == Phase::Real;
          Remember(event, keyInfo);
          return false;
        }
        if (!(keyInfo & 0x40000000u)) return false;
      }
    }
    event = {};
    event.active = true;

    event.test = phase == Phase::Test;
    event.real = phase == Phase::Real;
    event.preserved = phase == Phase::Preserved;
    event.modifier = modifier;
    if (keyboardPhase) Remember(event, keyInfo);
    return true;
  }
  bool held(unsigned letter) const { return events_[letter].active; }
  // 这次按键是不是和记着的那次同一个物理键(扫描码/扩展位一致)。
  // 路由用它区分「同一次按下的第二阶段」和「真的又按了一次」——
  // 后者绝不能吞,否则快速连打同一个字母就会丢字。
  bool sameKey(unsigned letter, std::uint32_t keyInfo) const {
    const Event& event = events_[letter];
    return event.active && (!event.hasKeyInfo || SameKey(event.keyInfo, keyInfo));
  }
  unsigned modifier(unsigned letter) const { return events_[letter].modifier; }
  bool paired(unsigned letter, Phase phase, std::uint32_t keyInfo) const {
    const Event& event = events_[letter];
    return event.active && phase != Phase::Preserved &&
           (!event.hasKeyInfo || SameKey(event.keyInfo, keyInfo)) &&
           !(phase == Phase::Test ? event.test : event.real);
  }
  void release(unsigned letter) { events_[letter] = {}; }
  void release(unsigned letter, std::uint32_t keyInfo) {
    Event& event = events_[letter];
    if (!event.hasKeyInfo || SameKey(event.keyInfo, keyInfo)) event = {};
  }
  void clear() { events_ = {}; }

 private:
  struct Event {
    bool active = false, test = false, real = false, preserved = false;
    bool hasKeyInfo = false;
    unsigned modifier = 0;
    std::uint32_t keyInfo = 0;
  };
  static constexpr std::uint32_t kKeyIdentityMask = 0x01ff0000u;
  static bool SameKey(std::uint32_t a, std::uint32_t b) {
    return (a & kKeyIdentityMask) == (b & kKeyIdentityMask);
  }
  static void Remember(Event& event, std::uint32_t keyInfo) {
    event.keyInfo = keyInfo;
    event.hasKeyInfo = true;
  }
  std::array<Event, 26> events_{};
};

}  // namespace nova::tsf
