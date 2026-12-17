// Copyright 2026 Google LLC.
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "tenji/kana_to_tenji.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include "absl/log/check.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/status/ret_check.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/embedded_tenji_data.h"
#include "tenji/tenji_data.h"
#include "tenji/util.h"
#include "unicode/edits.h"

namespace tenji {

namespace {

constexpr absl::string_view kAllCapsStart = "⠠⠠";
constexpr absl::string_view kHyphen = "⠤";

constexpr uint8_t kMinusSignIndex = BrailleSymbolToIndex(U'⠔');
constexpr uint8_t kDecimalDotIndex = BrailleSymbolToIndex(U'⠂');
constexpr uint8_t kNumberCommaIndex = BrailleSymbolToIndex(U'⠄');

// Appends a Braille symbol given its index ("⠀" = 0, "⠿" = 63) in code point
// order.
void AppendBrailleByIndex(unsigned index, std::string& out) {
  std::array<char, 3> sym = GetBrailleSymbolByIndex(index);
  out.append(sym.data(), sym.size());
}

void AppendBraille(absl::Span<const uint8_t> encoded_braille,
                   std::string& out) {
  for (const uint8_t braille_index : encoded_braille) {
    AppendBrailleByIndex(braille_index, out);
  }
}

// Returns the length in bytes of an ALL-CAPS prefix of `str` that should
// be preceded by `kAllCapsStart`.
size_t GetAllCapsPrefixLen(const TenjiData& data, absl::string_view str) {
  size_t len_bytes = 0;
  size_t len_matches = 0;
  while (!str.empty()) {
    const TenjiData::Value match = data.GetLongestPrefixMatch(str);
    if (match.key.empty()) break;
    str.remove_prefix(match.key.size());
    if (!match.value.IsLatinUpper() && match.key != "’" && match.key != "'") {
      if (len_matches < 2 || match.value.IsLatinLower()) return 0;
      return len_bytes;
    }
    len_bytes += match.key.size();
    ++len_matches;
  }
  return len_matches >= 2 ? len_bytes : 0;
}

// Returns the length in bytes of a numeric prefix of `str` (including spaces)
// that may be allowed in a span surrounded by `kLatinSpanStart` and
// `kLatinSpanEnd`.
size_t GetNumberInLatinSpanLen(const TenjiData& tenji_data,
                               absl::string_view str) {
  absl::string_view rest = str;
  size_t len_bytes = 0;
  bool prev_minus = false;
  while (!rest.empty()) {
    const TenjiData::Value longest_match =
        tenji_data.GetLongestPrefixMatch(rest);
    rest.remove_prefix(longest_match.key.size());
    if (longest_match.value.IsDigit()) {
      len_bytes += longest_match.key.size();
      continue;
    }
    if (prev_minus) break;
    const bool is_minus_sign =
        longest_match.value.symbols.size() == 1 &&
        longest_match.value.symbols[0] == kMinusSignIndex;
    prev_minus = is_minus_sign;
    if (!is_minus_sign && !longest_match.value.IsAllowedInLatinSpan()) break;
    len_bytes += longest_match.key.size();
  }

  // Remove trailing non-digits.
  absl::string_view span = str.substr(0, len_bytes);
  while (!span.empty()) {
    const absl::string_view cp_utf8 =
        subako_nlp::UnsafeLastUtf8CodePointSlice(span);
    const TenjiData::Value match = tenji_data.GetLongestPrefixMatch(cp_utf8);
    if (match.value.IsDigit()) break;
    span.remove_suffix(cp_utf8.size());
  }
  return span.size();
}

// Returns the length in bytes of the span of Latin-script `str` prefix that
// should be surrounded by `kLatinSpanStart` and `kLatinSpanEnd`.
//
// Requires: `str` is not empty.
size_t GetLatinSpanLen(const TenjiData& tenji_data, absl::string_view str) {
  // The span must start with a Latin character.
  if (const auto match = tenji_data.GetLongestPrefixMatch(str);
      !match.value.IsLatin() && !match.value.IsLatinContextOnly()) {
    return 0;
  }

  bool has_latin = false;
  size_t punct_count = 0;
  size_t len_bytes = 0;
  absl::string_view rest = str;
  while (!rest.empty()) {
    // See if a numeric span can be included into this foreign span.
    // We only allow it if it is followed by optional punctuation and then
    // a Latin character.
    if (has_latin) {
      if (const size_t num_span_len = GetNumberInLatinSpanLen(tenji_data, rest);
          num_span_len > 0) {
        bool allow_num_span = false;
        absl::string_view after_num_span = rest.substr(num_span_len);
        while (!after_num_span.empty()) {
          const TenjiData::Value match =
              tenji_data.GetLongestPrefixMatch(after_num_span);
          if (match.key.empty()) break;
          after_num_span.remove_prefix(match.key.size());
          if (match.value.IsAllowedInLatinSpan()) continue;
          allow_num_span = match.value.IsLatin();
          break;
        }
        if (!allow_num_span) break;
        ++punct_count;
        len_bytes += num_span_len;
        rest.remove_prefix(num_span_len);
      }
    }

    const TenjiData::Value match = tenji_data.GetLongestPrefixMatch(rest);
    if (match.key.empty()) break;
    rest.remove_prefix(match.key.size());
    if (match.value.IsAllowedInLatinSpan()) {
      if (match.value.IsLatinContextOnly()) has_latin = true;
      if (!match.value.IsAllowedInLatinWord()) ++punct_count;
    } else if (match.value.IsLatin()) {
      has_latin = true;
    } else {
      break;
    }
    len_bytes += match.key.size();
  }

  // Remove trailing whitespace.
  absl::string_view span = str.substr(0, len_bytes);
  while (!span.empty()) {
    size_t cp_len;
    const char32_t cp = subako_nlp::DecodeLastUtf8(span, &cp_len);
    if (cp != U' ' || cp == U'\u3000') break;
    span.remove_suffix(cp_len);
    --punct_count;
  }

  return has_latin && punct_count > 0 ? span.size() : 0;
}

// Returns true if `braille_index` is one of the 10 digit Braille cells
// (`⠁` through `⠚`), which share dot patterns with あ行 and ら行 kana.
constexpr bool IsDigitBrailleSymbol(uint8_t braille_index) {
  switch (braille_index) {
    case BrailleSymbolToIndex(U'⠁'):
    case BrailleSymbolToIndex(U'⠃'):
    case BrailleSymbolToIndex(U'⠉'):
    case BrailleSymbolToIndex(U'⠙'):
    case BrailleSymbolToIndex(U'⠑'):
    case BrailleSymbolToIndex(U'⠋'):
    case BrailleSymbolToIndex(U'⠛'):
    case BrailleSymbolToIndex(U'⠓'):
    case BrailleSymbolToIndex(U'⠊'):
    case BrailleSymbolToIndex(U'⠚'):
      return true;
    default:
      return false;
  }
}

}  // namespace

absl::StatusOr<std::string> KanaToTenji(absl::string_view text,
                                        icu::Edits* edits) {
  const TenjiData& data = GetEmbeddedTenjiData();
  std::string result;
  icu::Edits tenji_edits;
  enum class MatchType {
    kNone,
    kNumber,
    kLatin,
  };
  MatchType prev_match_type = MatchType::kNone;
  size_t latin_span_len = 0;
  while (!text.empty()) {
    if (text[0] == '\n') {
      result += '\n';
      text.remove_prefix(1);
      tenji_edits.addUnchanged(1);
      prev_match_type = MatchType::kNone;
      continue;
    }
    if (absl::StartsWith(text, "\r\n")) {
      absl::StrAppend(&result, "\r\n");
      text.remove_prefix(2);
      tenji_edits.addUnchanged(2);
      prev_match_type = MatchType::kNone;
      continue;
    }

    if (latin_span_len == 0) {
      latin_span_len = GetLatinSpanLen(data, text);
      if (latin_span_len > 0) {
        absl::StrAppend(&result, kLatinSpanStart);
        tenji_edits.addReplace(0, kLatinSpanStart.size());
      }
    }
    if (const size_t all_caps_len = GetAllCapsPrefixLen(data, text);
        all_caps_len > 0) {
      if (latin_span_len == 0 && prev_match_type != MatchType::kLatin) {
        absl::StrAppend(&result, kLatinWordStart);
        tenji_edits.addReplace(0, kLatinWordStart.size());
      }
      absl::StrAppend(&result, kAllCapsStart);
      tenji_edits.addReplace(0, kAllCapsStart.size());
      absl::string_view prefix = text.substr(0, all_caps_len);
      while (!prefix.empty()) {
        const TenjiData::Value match = data.GetLongestPrefixMatch(prefix);
        // For uppercase letters, the value begins with a capitalization mark
        // (`⠠`), which we omit because it is redundant with the all-caps prefix
        // (`⠠⠠`).
        absl::Span<const uint8_t> symbols = match.value.symbols;
        if (match.value.IsLatinUpper()) {
          DCHECK_GT(match.value.symbols.size(), 1);
          symbols.remove_prefix(1);
        }
        AppendBraille(symbols, result);
        tenji_edits.addReplace(match.key.size(), symbols.size() * 3);
        prefix.remove_prefix(match.key.size());
      }
      text.remove_prefix(all_caps_len);
      prev_match_type = MatchType::kLatin;
      if (latin_span_len > 0) {
        RET_QCHECK_GE(latin_span_len, all_caps_len);
        latin_span_len -= all_caps_len;
        if (latin_span_len == 0) {
          absl::StrAppend(&result, kLatinSpanEnd);
          tenji_edits.addReplace(0, kLatinSpanEnd.size());
          prev_match_type = MatchType::kNone;
        }
      }
      continue;
    }

    TenjiData::TrieMap::SearchResults results =
        data.trie_map.PrefixSearch(text);

    TenjiData::Value longest_match;
    for (const TenjiData::Value& value : results) {
      if (value.value.IsLatinContextOnly() && latin_span_len == 0) continue;
      if (value.key.size() > longest_match.key.size()) longest_match = value;
    }

    if (longest_match.key.empty()) {
      // Skip unsupported symbol.
      const size_t cp_len = subako_nlp::FirstUtf8CodePointLen(text.data());
      prev_match_type = MatchType::kNone;
      text.remove_prefix(cp_len);
      tenji_edits.addReplace(cp_len, 0);
      continue;
    }

    const absl::string_view key = longest_match.key;
    BrailleValue value = longest_match.value;

    text.remove_prefix(key.size());
    const TenjiData::Value next_match = data.GetLongestPrefixMatch(text);

    MatchType match_type = MatchType::kNone;
    if (value.IsDigit()) {
      match_type = MatchType::kNumber;
    } else if (value.IsLatin() || (value.IsAllowedInLatinWord() &&
                                   prev_match_type == MatchType::kLatin)) {
      match_type = MatchType::kLatin;
    } else if (prev_match_type == MatchType::kNumber &&
               next_match.value.IsDigit()) {
      // In non-Latin context, a decimal dot is represented by a "⠂" rather
      // than a "⠲".
      if (key == ".") {
        if (latin_span_len == 0) {
          value.symbols = absl::MakeSpan(&kDecimalDotIndex, 1);
        }
        // No need to add a number marker after a decimal dot, e.g.:
        // 2.5 is ⠼⠃⠂⠑ not ⠼⠃⠂⠼⠑
        match_type = MatchType::kNumber;
      } else if (key == ",") {
        // In a number, a comma is "⠄" rather than "⠰".
        value.symbols = absl::MakeSpan(&kNumberCommaIndex, 1);
        // No need to add a number marker after a comma.
        match_type = MatchType::kNumber;
      }
    }

    if (prev_match_type != MatchType::kNumber &&
        match_type == MatchType::kNumber) {
      if (!(prev_match_type == MatchType::kLatin && value.IsSuperscript())) {
        absl::StrAppend(&result, kNumStart);
        tenji_edits.addReplace(0, kNumStart.size());
      }
    } else if (prev_match_type != MatchType::kLatin &&
               match_type == MatchType::kLatin && latin_span_len == 0) {
      absl::StrAppend(&result, kLatinWordStart);
      tenji_edits.addReplace(0, kLatinWordStart.size());
    } else if (prev_match_type == MatchType::kNumber &&
               match_type == MatchType::kNone && !value.symbols.empty() &&
               IsDigitBrailleSymbol(value.symbols[0])) {
      absl::StrAppend(&result, kHyphen);
      tenji_edits.addReplace(0, kHyphen.size());
    } else if (prev_match_type == MatchType::kLatin &&
               match_type == MatchType::kNone &&
               !IsAsciiOrFullwidthAscii(key)) {
      absl::StrAppend(&result, kHyphen);
      tenji_edits.addReplace(0, kHyphen.size());
    }

    // Some punctuation in Braille is followed by whitespace, but if
    // the symbol is at the end of the text or if it is followed by a
    // newline, the trailing whitespace can be omitted.
    size_t num_spaces_after = value.NumSpacesAfterInValue();
    if (num_spaces_after == 0 && value.HasSpaceAfterInJapaneseContext() &&
        latin_span_len == 0 &&
        !(prev_match_type == MatchType::kNumber &&
          next_match.value.IsDigit())) {
      num_spaces_after = value.NumSpacesAfterInJapaneseContext();
    }
    if (num_spaces_after > 0) {
      if (key == " " || text.empty() || text[0] == '\n' ||
          absl::StartsWith(text, "\r\n")) {
        num_spaces_after = 0;
      } else if (!key.empty() &&
                 (key[0] == ' ' || absl::StartsWith(key, "\u3000"))) {
        --num_spaces_after;
        const absl::string_view key_after_space =
            key[0] == ' ' ? key.substr(1) : key.substr(3);
        if (!key_after_space.empty() &&
            (key_after_space[0] == ' ' ||
             absl::StartsWith(key_after_space, "\u3000"))) {
          --num_spaces_after;
        }
      }
    }
    if (key != " " && key != "\u3000") {
      while (value.EndsWithSpace()) value.symbols.remove_suffix(1);
    }
    if (value.symbols.empty()) {
      tenji_edits.addReplace(key.size(), 0);
    } else {
      AppendBraille(value.symbols, result);
      if (num_spaces_after > 0) {
        for (size_t i = 0; i < num_spaces_after; ++i) {
          AppendBrailleByIndex(kSpaceIndex, result);
        }
      }
      tenji_edits.addReplace(key.size(),
                             (value.symbols.size() + num_spaces_after) * 3);
    }

    prev_match_type = match_type;
    if (latin_span_len > 0) {
      RET_QCHECK_GE(latin_span_len, key.size());
      latin_span_len -= key.size();
      if (latin_span_len == 0) {
        absl::StrAppend(&result, kLatinSpanEnd);
        tenji_edits.addReplace(0, kLatinSpanEnd.size());
        prev_match_type = MatchType::kNone;
      }
    }
  }

  if (edits != nullptr) {
    ABSL_ASSIGN_OR_RETURN(*edits,
                          subako_nlp::ComposeEdits(*edits, tenji_edits));
  }

  return result;
}

size_t KanaToTenjiSupportedPrefixLen(absl::string_view text) {
  return GetEmbeddedTenjiData().GetLongestPrefixMatch(text).key.size();
}

bool HasTrailingSpaceInTenji(absl::string_view str) {
  const TenjiData& data = GetEmbeddedTenjiData();
  const std::optional<BrailleValue> result = data.trie_map[str];
  return result.has_value() && result->EndsWithSpace();
}

}  // namespace tenji
