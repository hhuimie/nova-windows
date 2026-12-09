#include <NovaLetterJumpTSF.h>

#include <cstdio>
#include <string>
#include <string_view>

using nova::tsf::LetterJumpCandidateInitials;
using nova::tsf::LetterJumpCandidateLetters;

static int failures = 0;
#define EXPECT(condition) do { if (!(condition)) { std::printf("FAIL line %d: %s\n", __LINE__, #condition); ++failures; } } while (0)

static std::wstring row(std::wstring_view flags, std::size_t from,
                        std::size_t to, std::wstring_view key,
                        std::wstring_view text) {
  return std::wstring(flags) + L"\t" + std::to_wstring(from) + L"\t" +
         std::to_wstring(to) + L"\t" + std::wstring(key) + L"\t" +
         std::wstring(text);
}

static bool has(const std::array<bool, 26>& letters, wchar_t c) {
  return letters[static_cast<std::size_t>(c - L'a')];
}

static std::array<bool, 26> set(std::wstring_view text) {
  std::array<bool, 26> letters{};
  for (wchar_t c : text) letters[static_cast<std::size_t>(c - L'a')] = true;
  return letters;
}

int main() {
  {
    const auto tree = row(L"", 0, 6, L"anything", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"wwufme", L"", L"");
    EXPECT(has(letters, L'w') && has(letters, L'u') && has(letters, L'm'));
    EXPECT(!has(letters, L'f') && !has(letters, L'e'));
  }
  {
    const auto tree = row(L"", 0, 6, L"anything", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"wzufme", L"", L"");
    EXPECT(has(letters, L'w') && has(letters, L'u') && has(letters, L'm'));
    EXPECT(!has(letters, L'z') && !has(letters, L'f') && !has(letters, L'e'));
  }
  {
    // Microsoft double-pinyin maps raw i to internal u; routing must use raw.
    const auto tree = row(L"", 0, 2, L"x", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"uu", L"iu", L"0,1,2");
    EXPECT(has(letters, L'i') && !has(letters, L'u'));
  }
  {
    // Flypy raw wwufme maps to internal wzufme; z is not a Chinese initial.
    const auto tree = row(L"", 0, 6, L"wzufme", L"为什么");
    const auto letters = LetterJumpCandidateInitials(tree, L"wzufme", L"wwufme",
                                                       L"0,0,2,2,4,4,6");
    EXPECT(has(letters, L'w') && has(letters, L'u') && has(letters, L'm'));
    EXPECT(!has(letters, L'z') && !has(letters, L'f') && !has(letters, L'e'));
  }
  {
    // Xiaohe auxiliary letters are appended to the preceding internal syllable.
    const auto tree = row(L"", 0, 7, L"x", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"wzBufme", L"wwufme",
                                                       L"0,0,2,2,2,4,4,6");
    EXPECT(has(letters, L'w') && has(letters, L'u') && has(letters, L'm'));
    EXPECT(!has(letters, L'z') && !has(letters, L'b') && !has(letters, L'f'));
  }
  {
    // A trailing flypy single-letter b is a one-key unfinished syllable: it has no
    // candidate row, but the engine still gives it a target, so it is locatable.
    const auto tree = row(L"0sa0", 0, 6, L"wzufme", L"为什么");
    const auto letters = LetterJumpCandidateInitials(tree, L"wzufmeb", L"wwufmeb",
                                                       L"0,0,2,2,4,4,6,7");
    EXPECT(has(letters, L'w') && has(letters, L'u') && has(letters, L'm'));
    EXPECT(has(letters, L'b'));
  }
  {
    // The raw apostrophe is a separator; it must not become an initial.
    const auto tree = row(L"", 0, 4, L"nini", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"nini", L"ni'ni",
                                                       L"0,0,2,3,5");
    EXPECT(has(letters, L'n') && !has(letters, L'i'));
  }
  {
    const auto tree = row(L"", 0, 4, L"nini", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"nini", L"ni'ni", L"0,1,2,4,5");
    EXPECT(has(letters, L'n') && !has(letters, L'i'));
  }
  {
    const auto tree = row(L"", 0, 6, L"x", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"aaBBcc", L"", L"");
    EXPECT(has(letters, L'a') && has(letters, L'c') && !has(letters, L'b'));
  }
  {
    const auto valid = row(L"", 0, 2, L"aa", L"candidate");
    const auto typo = row(L"t", 2, 4, L"bb", L"tail");
    const auto letters = LetterJumpCandidateInitials(valid + L"\n" + typo, L"aabb", L"", L"");
    EXPECT(has(letters, L'a') && has(letters, L'b'));
  }
  {
    const auto valid = row(L"", 0, 2, L"aa", L"candidate");
    const auto empty = row(L"", 2, 4, L"bb", L"");
    const auto letters = LetterJumpCandidateInitials(valid + L"\n" + empty, L"aabb", L"", L"");
    EXPECT(has(letters, L'a') && has(letters, L'b'));
  }
  {
    const auto tree = row(L"", 0, 4, L"nini", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"nini", L"ni'ni", L"0,2,1,2,5");
    EXPECT(!letters[0] && !letters[13] && !letters[8]);
  }
  {
    const auto tree = row(L"", 0, 4, L"nini", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"nini", L"ni'ni", L"0,1,2,4");
    EXPECT(!letters[0] && !letters[13] && !letters[8]);
  }
  {
    const auto letters = LetterJumpCandidateInitials(L"bad row", L"aa", L"", L"");
    EXPECT(!letters[0] && !letters[13]);
  }
  {
    const auto tree = row(L"", 0, 5, L"partial-V", L"candidate");
    const auto letters = LetterJumpCandidateInitials(tree, L"niVaa", L"", L"");
    EXPECT(has(letters, L'n') && has(letters, L'a'));
  }
  {
    const auto tree = row(L"0sa0", 0, 6, L"wzufme", L"为什么");
    const auto letters = LetterJumpCandidateLetters(tree, L"wzufme", L"wwufme",
                                                    L"0,0,2,2,4,4,6");
    EXPECT(letters.any == set(L"wufme"));
    EXPECT(letters.initials == set(L"wum"));
    EXPECT(letters.forMode(0) == set(L"wufme"));
    EXPECT(letters.forMode(1) == set(L"wum"));
    EXPECT(letters.forMode(2) == set(L"wum"));
    EXPECT(letters.forMode(99) == set(L"wum"));
  }
  {
    // A pending raw b is outside every candidate range, even when map is valid.
    const auto tree = row(L"0sa0", 0, 6, L"wzufme", L"为什么");
    const auto letters = LetterJumpCandidateLetters(tree, L"wzufmeb", L"wwufmeb",
                                                    L"0,0,2,2,4,4,6,7");
    EXPECT(letters.any == set(L"wufmeb"));
    EXPECT(letters.initials == set(L"wumb"));
  }
  {
    // Separate candidate rows cover only their own raw intervals.
    const auto tree = row(L"", 0, 2, L"wz", L"为") + L"\n" +
                      row(L"", 4, 6, L"me", L"么");
    const auto letters = LetterJumpCandidateLetters(tree, L"wzufme", L"wwufme",
                                                    L"0,0,2,2,4,4,6");
    EXPECT(letters.any == set(L"wufme"));
    EXPECT(letters.initials == set(L"wum"));
  }
  {
    const auto valid = row(L"", 0, 2, L"aa", L"candidate");
    const auto typo = row(L"t", 2, 4, L"bc", L"tail");
    const auto empty = row(L"", 4, 6, L"de", L"");
    const auto letters = LetterJumpCandidateLetters(valid + L"\n" + typo + L"\n" + empty,
                                                    L"aabcde", L"", L"");
    EXPECT(letters.any == set(L"abcde"));
    EXPECT(letters.initials == set(L"abd"));
  }
  {
    // An empty displayed candidate remains empty when alternative fields follow.
    const auto tree = row(L"", 0, 2, L"aa", L"\talternative");
    const auto letters = LetterJumpCandidateLetters(tree, L"aa", L"", L"");
    EXPECT(letters.any == set(L"a"));
    EXPECT(letters.initials == set(L"a"));
  }
  {
    const auto tree = row(L"", 0, 2, L"aa", L"candidate") + L"\r\n" +
                      row(L"", 2, 4, L"bb", L"") + L"\r";
    const auto letters = LetterJumpCandidateLetters(tree, L"aabb", L"", L"");
    EXPECT(letters.any == set(L"ab"));
    EXPECT(letters.initials == set(L"ab"));
  }
  {
    // The second internal syllable begins before the row end but is not covered.
    const auto tree = row(L"", 0, 3, L"ab", L"candidate");
    const auto letters = LetterJumpCandidateLetters(tree, L"abcd", L"", L"");
    EXPECT(letters.any == set(L"abcd"));
    EXPECT(letters.initials == set(L"ac"));
  }
  {
    const auto tree = row(L"", 2, 4, L"uu", L"candidate");
    const auto letters = LetterJumpCandidateLetters(tree, L"wzuub", L"wwiub",
                                                    L"0,0,2,2,4,5");
    EXPECT(letters.any == set(L"wiub"));
    EXPECT(letters.initials == set(L"wib"));
  }
  {
    // Internal auxiliary positions need not occupy any raw letter.
    const auto tree = row(L"", 0, 7, L"wzBufme", L"candidate");
    const auto letters = LetterJumpCandidateLetters(tree, L"wzBufme", L"wwufme",
                                                    L"0,0,2,2,2,4,4,6");
    EXPECT(letters.any == set(L"wufme"));
    EXPECT(letters.initials == set(L"wum"));
  }
  {
    // Raw uppercase is not folded into a lowercase shortcut by HandleLetterJump.
    const auto tree = row(L"", 0, 7, L"wzBufme", L"candidate");
    const auto letters = LetterJumpCandidateLetters(tree, L"wzBufme", L"wwBufme",
                                                    L"0,0,2,3,3,5,5,7");
    EXPECT(letters.any == set(L"wufme"));
    EXPECT(letters.initials == set(L"wum"));
  }
  {
    const auto tree = row(L"", 0, 6, L"aaBBcc", L"candidate");
    const auto letters = LetterJumpCandidateLetters(tree, L"aaBBcc", L"", L"");
    EXPECT(letters.any == set(L"ac"));
    EXPECT(letters.initials == set(L"ac"));
  }
  {
    const auto tree = row(L"", 0, 4, L"nini", L"candidate");
    const auto letters = LetterJumpCandidateLetters(tree, L"nini", L"ni'ni",
                                                    L"0,0,2,3,5");
    EXPECT(letters.any == set(L"ni"));
    EXPECT(letters.initials == set(L"n"));
  }
  {
    const auto tree = row(L"", 0, 4, L"nini", L"candidate");
    for (const auto mapping : {L"0,2,1,2,5", L"0,1,2,4", L"0,1,2,4,6",
                               L"0,1,2,4,4", L"0,1,2,4,5,5"}) {
      const auto letters = LetterJumpCandidateLetters(tree, L"nini", L"ni'ni", mapping);
      EXPECT(letters.any == set(L""));
      EXPECT(letters.initials == set(L""));
    }
  }
  {
    const auto valid = row(L"", 0, 2, L"aa", L"candidate");
    for (const auto& tree : {std::wstring{}, std::wstring(L"bad row"),
                             valid + L"\nbad row", row(L"", 4, 2, L"aa", L"candidate"),
                             row(L"", 0, 5, L"aa", L"candidate")}) {
      const auto letters = LetterJumpCandidateLetters(tree, L"aabb", L"", L"");
      EXPECT(letters.any == set(L""));
      EXPECT(letters.initials == set(L""));
    }
  }
  std::printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
  return failures ? 1 : 0;
}
