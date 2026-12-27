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

#include "tenji/kanji_numerals.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/semiotic/japanese_semiotic_type.h"
#include "subako_nlp/unicode/utf8_decode.h"

namespace tenji {
namespace {

using ::mecari::JapaneseSemioticType;
using ::tenji::kanji_numerals_internal::NodeView;

int KanjiDigitValue(char32_t cp) {
  switch (cp) {
    case U'〇':
    case U'零':
      return 0;
    case U'一':
    case U'壱':
      return 1;
    case U'二':
    case U'弐':
      return 2;
    case U'三':
    case U'参':
      return 3;
    case U'四':
      return 4;
    case U'五':
      return 5;
    case U'六':
      return 6;
    case U'七':
      return 7;
    case U'八':
      return 8;
    case U'九':
      return 9;
    default:
      return -1;
  }
}

int KanjiSubMyriadPower(char32_t cp) {
  switch (cp) {
    case U'十':
    case U'拾':
      return 10;
    case U'百':
      return 100;
    case U'千':
      return 1000;
    default:
      return -1;
  }
}

bool IsPureSubMyriadKanjiNumeral(absl::string_view surface) {
  if (surface.empty()) return false;
  while (!surface.empty()) {
    const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&surface);
    if (KanjiDigitValue(cp) == -1 && KanjiSubMyriadPower(cp) == -1) {
      return false;
    }
  }
  return true;
}

std::optional<std::pair<absl::string_view, absl::string_view>>
SplitPureSubMyriadKanjiDecimal(absl::string_view surface) {
  constexpr absl::string_view kMiddleDot = "・";
  const size_t dot_pos = surface.find(kMiddleDot);
  if (dot_pos == absl::string_view::npos) return std::nullopt;
  const absl::string_view int_part = surface.substr(0, dot_pos);
  const absl::string_view frac_part =
      surface.substr(dot_pos + kMiddleDot.size());
  if (frac_part.empty() || !IsPureSubMyriadKanjiNumeral(int_part)) {
    return std::nullopt;
  }
  for (absl::string_view s = frac_part; !s.empty();) {
    if (KanjiDigitValue(subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&s)) ==
        -1) {
      return std::nullopt;
    }
  }
  return std::pair<absl::string_view, absl::string_view>{int_part, frac_part};
}

bool IsAsciiNumericSurface(absl::string_view surface) {
  bool has_digit = false;
  while (!surface.empty()) {
    const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&surface);
    if ((cp >= U'0' && cp <= U'9') || (cp >= U'０' && cp <= U'９')) {
      has_digit = true;
      continue;
    }
    if (cp == U'.' || cp == U',') continue;
    return false;
  }
  return has_digit;
}

bool IsConvertibleSemioticType(JapaneseSemioticType type) {
  switch (type) {
    case JapaneseSemioticType::INTEGER:
    case JapaneseSemioticType::DECIMAL:
    case JapaneseSemioticType::DECIMAL_S:
    case JapaneseSemioticType::DIGITS:
    case JapaneseSemioticType::DIGITS_S:
    case JapaneseSemioticType::DIGITS_ZERO_REI:
    case JapaneseSemioticType::DIGITS_ZERO_REI_S:
    case JapaneseSemioticType::DIGITS_ZERO_MARU:
    case JapaneseSemioticType::DIGITS_ZERO_MARU_S:
      return true;
    default:
      return false;
  }
}

bool IsZeroMaruSemioticType(JapaneseSemioticType type) {
  return type == JapaneseSemioticType::DIGITS_ZERO_MARU ||
         type == JapaneseSemioticType::DIGITS_ZERO_MARU_S;
}

// Kun'yomi counter/date readings produced by Mecari's counter sandhi rules on
// semiotic INTEGER nodes (e.g. `一人/ひとり`, `三日/みっか`, `十日/とーか`,
// `一つ/ひとつ`, `四つ/よっつ`, `一箱/ひとはこ`, `三部屋/みへや`). In Japanese
// Braille these stay in kana, except for `十四日` (`14か`) and `二十四日`
// (`24か`).
bool IsKunyomiSandhiPron(absl::string_view pron) {
  return pron == "ひと" || pron == "ふた" || pron == "ふつ" || pron == "み" ||
         pron == "みっ" || pron == "よっ" || pron == "いつ" || pron == "むい" ||
         pron == "むっ" || pron == "なの" || pron == "よー" || pron == "よう" ||
         pron == "や" || pron == "やっ" || pron == "ここの" || pron == "とー" ||
         pron == "とお";
}

absl::Span<const absl::string_view> DigitOnyomiProns(int digit) {
  static constexpr absl::string_view kZero[] = {"ぜろ", "れー", "れい"};
  static constexpr absl::string_view kOne[] = {"いち", "いっ"};
  static constexpr absl::string_view kTwo[] = {"に", "にい"};
  static constexpr absl::string_view kThree[] = {"さん"};
  static constexpr absl::string_view kFour[] = {"し", "しい", "よん", "よ"};
  static constexpr absl::string_view kFive[] = {"ご", "ごお"};
  static constexpr absl::string_view kSix[] = {"ろく", "ろっ"};
  static constexpr absl::string_view kSeven[] = {"しち", "なな"};
  static constexpr absl::string_view kEight[] = {"はち", "はっ"};
  static constexpr absl::string_view kNine[] = {"きゅー", "く", "くー"};
  switch (digit) {
    case 0:
      return kZero;
    case 1:
      return kOne;
    case 2:
      return kTwo;
    case 3:
      return kThree;
    case 4:
      return kFour;
    case 5:
      return kFive;
    case 6:
      return kSix;
    case 7:
      return kSeven;
    case 8:
      return kEight;
    case 9:
      return kNine;
    default:
      return {};
  }
}

bool IsStandardDigitPron(int digit, absl::string_view pron) {
  for (absl::string_view candidate : DigitOnyomiProns(digit)) {
    if (pron == candidate) return true;
  }
  return false;
}

bool IsStandardPowerPron(int power, absl::string_view pron) {
  switch (power) {
    case 10:
      return pron == "じゅー" || pron == "じゅっ" || pron == "じっ";
    case 100:
      return pron == "ひゃく" || pron == "びゃく" || pron == "ぴゃく" ||
             pron == "ひゃっ" || pron == "びゃっ" || pron == "ぴゃっ";
    case 1000:
      return pron == "せん" || pron == "ぜん";
    default:
      return false;
  }
}

bool IsStandardTwoCharDigitPowerPron(int digit, int power,
                                     absl::string_view pron) {
  if (digit < 1 || digit > 9) return false;
  for (absl::string_view prefix : DigitOnyomiProns(digit)) {
    if (absl::StartsWith(pron, prefix) &&
        IsStandardPowerPron(power, pron.substr(prefix.size()))) {
      return true;
    }
  }
  return false;
}

bool IsStandardMultiDigitPron(absl::Span<const int> digits,
                              absl::string_view pron) {
  if (digits.empty()) return pron.empty();
  for (absl::string_view prefix : DigitOnyomiProns(digits[0])) {
    if (absl::StartsWith(pron, prefix) &&
        IsStandardMultiDigitPron(digits.subspan(1),
                                 pron.substr(prefix.size()))) {
      return true;
    }
  }
  return false;
}

// Validates that a non-semiotic node inside a place-value kanji numeral span
// has a standard numeric reading (not a kun'yomi or proper-noun reading such as
// `二十{はつ}`, `十{とー}`, `八百{やお}`, `九十九{つくも}`,
// `五十六{いそろく}`).
bool IsValidPlaceValueNodePron(const NodeView& node) {
  if (node.has_valid_place_value_subnodes) return true;
  if (!node.has_single_subnode) return false;
  return kanji_numerals_internal::IsValidPlaceValuePiece(node.surface,
                                                         node.first_pron);
}

bool CanJoinNonSemioticKanjiRun(const NodeView& node) {
  return node.semiotic_type == JapaneseSemioticType::NONE &&
         (node.has_single_subnode || node.has_valid_place_value_subnodes) &&
         IsPureSubMyriadKanjiNumeral(node.surface);
}

bool IsFollowedByDayKa(const NodeView* next) {
  return next != nullptr && absl::StartsWith(next->surface, "日") &&
         absl::StartsWith(next->first_pron, "か");
}

bool IsFollowedByNonNumericSuffix(const NodeView* next) {
  if (next == nullptr) return false;
  // Iteration mark (e.g. 三々五々).
  if (absl::StartsWith(next->surface, "々")) return true;
  // Approximate suffixes (e.g. 十数人, 百数十人, 二十数年, 十余年, 百余名,
  // 千余人, 十余日).
  if (absl::StartsWith(next->surface, "数") &&
      absl::StartsWith(next->first_pron, "すー")) {
    return true;
  }
  if (absl::StartsWith(next->surface, "余") &&
      absl::StartsWith(next->first_pron, "よ")) {
    return true;
  }
  return false;
}

bool IsIndefiniteQuantifierPrefix(const NodeView& prev) {
  if (!prev.has_single_subnode) return false;
  return (prev.surface == "数" && prev.first_pron == "すー") ||
         (prev.surface == "何" && prev.first_pron == "なん") ||
         (prev.surface == "幾" && prev.first_pron == "いく");
}

bool IsKunyomiCounterOrIdiom(const NodeView& node, const NodeView* next) {
  if (next == nullptr) return false;
  const bool is_four_yo =
      absl::EndsWith(node.surface, "四") && node.last_pron == "よ";
  const bool is_seven_nana =
      absl::EndsWith(node.surface, "七") && node.last_pron == "なな";
  if (!is_four_yo && !is_seven_nana) return false;
  if (next->surface == "つ" || next->surface == "ツ" || next->surface == "ッ") {
    return true;
  }
  if ((next->surface == "重" && next->first_pron == "え") ||
      (next->surface == "月" && next->first_pron == "つき")) {
    return true;
  }
  if (is_four_yo && (next->surface == "晩" || next->surface == "部屋")) {
    return true;
  }
  if (is_seven_nana && (next->surface == "不思議" || next->surface == "転び")) {
    return true;
  }
  return false;
}

// Suffixes after `一番` that unambiguously indicate ordinal/numbered usage
// (`1ばん...`) rather than the superlative adverb `最も` (`いちばん...`).
bool IsNumericIchibanSuffix(absl::string_view next_surface) {
  static constexpr absl::string_view kSuffixes[] = {
      "目",   "乗り", "線",   "街",   "館",   "艦",     "隊", "機",
      "打者", "風呂", "列車", "電車", "バス", "ホーム", "槍", "星",
      "鶏",   "茶",   "搾り", "出汁", "くじ", "地",     "号", "コース",
  };
  for (absl::string_view suffix : kSuffixes) {
    if (next_surface == suffix) return true;
  }
  return false;
}

std::optional<KanjiNumeralSpan> TryConvertSemioticKanjiNode(
    absl::Span<const NodeView> nodes, size_t i) {
  const NodeView& node = nodes[i];
  if (node.last_pron.empty()) return std::nullopt;

  const NodeView* next =
      (i + 1 < nodes.size() && !nodes[i + 1].has_leading_whitespace)
          ? &nodes[i + 1]
          : nullptr;
  if (IsFollowedByNonNumericSuffix(next) ||
      IsKunyomiCounterOrIdiom(node, next)) {
    return std::nullopt;
  }

  if (node.semiotic_type == JapaneseSemioticType::DECIMAL ||
      node.semiotic_type == JapaneseSemioticType::DECIMAL_S) {
    const std::optional<std::pair<absl::string_view, absl::string_view>> parts =
        SplitPureSubMyriadKanjiDecimal(node.surface);
    if (!parts.has_value()) return std::nullopt;
    const auto [int_part, frac_part] = *parts;

    absl::string_view int_rest = int_part;
    const bool int_starts_with_power =
        KanjiSubMyriadPower(
            subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&int_rest)) != -1;
    bool int_has_power = int_starts_with_power;
    while (!int_has_power && !int_rest.empty()) {
      if (KanjiSubMyriadPower(
              subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&int_rest)) != -1) {
        int_has_power = true;
      }
    }
    if (int_starts_with_power && i > 0 && !node.has_leading_whitespace &&
        (IsAsciiNumericSurface(nodes[i - 1].surface) ||
         IsIndefiniteQuantifierPrefix(nodes[i - 1]))) {
      return std::nullopt;
    }

    std::string int_ascii;
    if (int_has_power) {
      const std::optional<int> parsed = ParseSubMyriadKanjiNumeral(int_part);
      if (!parsed.has_value()) return std::nullopt;
      int_ascii = absl::StrCat(*parsed);
    } else {
      for (absl::string_view s = int_part; !s.empty();) {
        const int d =
            KanjiDigitValue(subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&s));
        int_ascii.push_back(static_cast<char>('0' + d));
      }
    }
    std::string frac_ascii;
    for (absl::string_view s = frac_part; !s.empty();) {
      const int d =
          KanjiDigitValue(subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&s));
      frac_ascii.push_back(static_cast<char>('0' + d));
    }
    return KanjiNumeralSpan{
        .begin_node = i,
        .end_node = i + 1,
        .digits = absl::StrCat(int_ascii, ".", frac_ascii),
        .is_ichiban = false,
        .is_positional = !int_has_power,
    };
  }

  absl::string_view rest = node.surface;
  const bool starts_with_power =
      KanjiSubMyriadPower(subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&rest)) !=
      -1;
  bool has_power = starts_with_power;
  while (!has_power && !rest.empty()) {
    if (KanjiSubMyriadPower(
            subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&rest)) != -1) {
      has_power = true;
    }
  }

  if (starts_with_power && i > 0 && !node.has_leading_whitespace &&
      (IsAsciiNumericSurface(nodes[i - 1].surface) ||
       IsIndefiniteQuantifierPrefix(nodes[i - 1]))) {
    return std::nullopt;
  }

  const bool followed_by_day_ka = IsFollowedByDayKa(next);
  if (has_power) {
    const std::optional<int> parsed = ParseSubMyriadKanjiNumeral(node.surface);
    if (!parsed.has_value()) return std::nullopt;
    // Special kun'yomi dates `十日` (`とーか`) and `二十日` (`はつか`) stay in
    // kana.
    if (followed_by_day_ka && (*parsed <= 10 || *parsed == 20)) {
      return std::nullopt;
    }
    // Exception in Japanese Braille: `十四日` (`14か`) and `二十四日` (`24か`)
    // are written as numbers even though `四` is read `よっ`.
    const bool is_14_or_24_day_ka =
        followed_by_day_ka && (*parsed == 14 || *parsed == 24);
    if (IsKunyomiSandhiPron(node.last_pron) &&
        !(is_14_or_24_day_ka && node.last_pron == "よっ")) {
      return std::nullopt;
    }
    return KanjiNumeralSpan{
        .begin_node = i,
        .end_node = i + 1,
        .digits = absl::StrCat(*parsed),
        .is_ichiban = false,
        .is_positional = false,
    };
  }

  std::string ascii_digits;
  bool all_zero = true;
  for (absl::string_view s = node.surface; !s.empty();) {
    const int d =
        KanjiDigitValue(subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&s));
    ascii_digits.push_back(static_cast<char>('0' + d));
    if (d != 0) all_zero = false;
  }
  // Placeholder circle marks (`〇`, `〇〇` read `まる`) stay in kana.
  if (IsZeroMaruSemioticType(node.semiotic_type) && all_zero) {
    return std::nullopt;
  }
  if (followed_by_day_ka || IsKunyomiSandhiPron(node.last_pron)) {
    return std::nullopt;
  }
  return KanjiNumeralSpan{
      .begin_node = i,
      .end_node = i + 1,
      .digits = std::move(ascii_digits),
      .is_ichiban = false,
      .is_positional = true,
  };
}

}  // namespace

std::optional<int> ParseSubMyriadKanjiNumeral(absl::string_view surface) {
  int value = 0;
  int last_power = 10000;
  int pending_digit = -1;
  bool has_power = false;
  while (!surface.empty()) {
    const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&surface);
    if (const int digit = KanjiDigitValue(cp); digit != -1) {
      if (digit == 0 || pending_digit != -1) return std::nullopt;
      pending_digit = digit;
    } else if (const int power = KanjiSubMyriadPower(cp); power != -1) {
      if (power >= last_power) return std::nullopt;
      const int coeff = pending_digit == -1 ? 1 : pending_digit;
      value += coeff * power;
      pending_digit = -1;
      last_power = power;
      has_power = true;
    } else {
      return std::nullopt;
    }
  }
  if (!has_power) return std::nullopt;
  if (pending_digit != -1) value += pending_digit;
  return value;
}

namespace kanji_numerals_internal {

bool IsValidPlaceValuePiece(absl::string_view surface, absl::string_view pron) {
  absl::InlinedVector<char32_t, 4> cps;
  absl::string_view rest = surface;
  while (!rest.empty()) {
    cps.push_back(subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&rest));
  }
  if (cps.size() == 1) {
    if (const int d = KanjiDigitValue(cps[0]); d != -1) {
      return IsStandardDigitPron(d, pron);
    }
    if (const int p = KanjiSubMyriadPower(cps[0]); p != -1) {
      return IsStandardPowerPron(p, pron);
    }
    return false;
  }
  if (cps.size() == 2) {
    const int d = KanjiDigitValue(cps[0]);
    const int p = KanjiSubMyriadPower(cps[1]);
    if (d >= 1 && p != -1) {
      return IsStandardTwoCharDigitPowerPron(d, p, pron);
    }
  }
  return false;
}

std::vector<KanjiNumeralSpan> FindKanjiNumeralSpansFromNodeViews(
    absl::Span<const NodeView> nodes) {
  std::vector<KanjiNumeralSpan> spans;
  size_t i = 0;
  while (i < nodes.size()) {
    // 1. Semiotic pure sub-myriad Kanji numeral node populated by Mecari.
    const JapaneseSemioticType type = nodes[i].semiotic_type;
    const bool is_semiotic_decimal = type == JapaneseSemioticType::DECIMAL ||
                                     type == JapaneseSemioticType::DECIMAL_S;
    if (IsConvertibleSemioticType(type) &&
        (is_semiotic_decimal
             ? SplitPureSubMyriadKanjiDecimal(nodes[i].surface).has_value()
             : IsPureSubMyriadKanjiNumeral(nodes[i].surface))) {
      if (std::optional<KanjiNumeralSpan> span =
              TryConvertSemioticKanjiNode(nodes, i);
          span.has_value()) {
        spans.push_back(*std::move(span));
      }
      ++i;
      continue;
    }

    // 2. Lexicalized `一番` (`いちばん`) when followed by an ordinal or
    // numbered-item suffix (e.g. `一番目` -> `1ばんめ`, `一番乗り` ->
    // `1ばんのり`).
    if (nodes[i].has_single_subnode && nodes[i].surface == "一番" &&
        nodes[i].first_pron == "いちばん") {
      const bool preceded_by_numeral =
          i > 0 && !nodes[i].has_leading_whitespace &&
          IsPureSubMyriadKanjiNumeral(nodes[i - 1].surface);
      if (!preceded_by_numeral && i + 1 < nodes.size() &&
          !nodes[i + 1].has_leading_whitespace &&
          IsNumericIchibanSuffix(nodes[i + 1].surface)) {
        spans.push_back(KanjiNumeralSpan{
            .begin_node = i,
            .end_node = i + 1,
            .digits = "1",
            .is_ichiban = true,
        });
      }
      ++i;
      continue;
    }

    // 3. Fallback for non-semiotic dictionary Kanji numeral nodes that Mecari
    // emits without a semiotic tag (e.g. split `十`+`二`+`月`, `十`+`七`+`日`,
    // `三百`+`五`+`十`+`五`, or single digits with alternate on'yomi such as
    // `七/しち` in `七人` and `九/く` in `九年`).
    if (!CanJoinNonSemioticKanjiRun(nodes[i])) {
      ++i;
      continue;
    }

    size_t j = i + 1;
    while (j < nodes.size() && !nodes[j].has_leading_whitespace &&
           CanJoinNonSemioticKanjiRun(nodes[j])) {
      ++j;
    }

    const NodeView* next =
        (j < nodes.size() && !nodes[j].has_leading_whitespace) ? &nodes[j]
                                                               : nullptr;
    if (IsFollowedByNonNumericSuffix(next)) {
      i = j;
      continue;
    }

    absl::string_view first_surface = nodes[i].surface;
    const bool starts_with_power =
        KanjiSubMyriadPower(
            subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&first_surface)) != -1;
    std::string concat_surface;
    bool has_power = false;
    for (size_t k = i; k < j; ++k) {
      absl::StrAppend(&concat_surface, nodes[k].surface);
      absl::string_view rest = nodes[k].surface;
      while (!rest.empty()) {
        if (KanjiSubMyriadPower(
                subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&rest)) != -1) {
          has_power = true;
        }
      }
    }

    if (has_power) {
      if (starts_with_power && i > 0 && !nodes[i].has_leading_whitespace &&
          (IsAsciiNumericSurface(nodes[i - 1].surface) ||
           IsIndefiniteQuantifierPrefix(nodes[i - 1]))) {
        i = j;
        continue;
      }

      const std::optional<int> parsed =
          ParseSubMyriadKanjiNumeral(concat_surface);
      if (!parsed.has_value()) {
        i = j;
        continue;
      }

      const bool followed_by_day_ka = IsFollowedByDayKa(next);
      if (followed_by_day_ka && (*parsed <= 10 || *parsed == 20)) {
        i = j;
        continue;
      }

      bool all_valid = true;
      for (size_t k = i; k < j; ++k) {
        if (IsValidPlaceValueNodePron(nodes[k])) {
          if (k == j - 1 && IsKunyomiCounterOrIdiom(nodes[k], next)) {
            all_valid = false;
            break;
          }
          continue;
        }
        if (k == j - 1 && (*parsed == 14 || *parsed == 24) &&
            followed_by_day_ka && nodes[k].has_single_subnode &&
            nodes[k].surface == "四" && nodes[k].first_pron == "よっ") {
          continue;
        }
        all_valid = false;
        break;
      }

      if (all_valid) {
        spans.push_back(KanjiNumeralSpan{
            .begin_node = i,
            .end_node = j,
            .digits = absl::StrCat(*parsed),
            .is_ichiban = false,
            .is_positional = false,
        });
      }
      i = j;
      continue;
    }

    // Positional kanji digits only (no `十`/`拾`/`百`/`千`).
    std::string ascii_digits;
    for (absl::string_view rest = concat_surface; !rest.empty();) {
      const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&rest);
      ascii_digits.push_back(static_cast<char>('0' + KanjiDigitValue(cp)));
    }

    if (j - i == 1) {
      // Single non-semiotic Kanji digit node (e.g. `七/しち` in `七人`, `九/く`
      // in `九年`). Single multi-digit-only lexicon nodes (e.g. `九九`,
      // `七五三`, `二三`, `四五`, `一二三`) are lexicalized words and stay in
      // kana.
      if (nodes[i].has_single_subnode && ascii_digits.size() == 1) {
        const int digit = ascii_digits[0] - '0';
        if (IsStandardDigitPron(digit, nodes[i].first_pron) &&
            !IsFollowedByDayKa(next) &&
            !IsKunyomiCounterOrIdiom(nodes[i], next)) {
          spans.push_back(KanjiNumeralSpan{
              .begin_node = i,
              .end_node = j,
              .digits = std::move(ascii_digits),
              .is_ichiban = false,
              .is_positional = true,
          });
        }
      }
      i = j;
      continue;
    }

    // Multi-node non-semiotic positional digit run (e.g. alternate on'yomi
    // readings like `一九四五` -> `いち く し ご` or `〇七` -> `ぜろ しち`,
    // and backward compatibility with models trained without Kanji semiotics).
    bool valid_positional = !IsKunyomiCounterOrIdiom(nodes[j - 1], next) &&
                            !IsFollowedByDayKa(next);
    for (size_t k = i; valid_positional && k < j; ++k) {
      if (!nodes[k].has_single_subnode) {
        valid_positional = false;
        break;
      }
      absl::InlinedVector<int, 4> node_digits;
      for (absl::string_view rest = nodes[k].surface; !rest.empty();) {
        const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&rest);
        node_digits.push_back(KanjiDigitValue(cp));
      }
      if (!IsStandardMultiDigitPron(node_digits, nodes[k].first_pron)) {
        valid_positional = false;
        break;
      }
    }
    if (valid_positional) {
      spans.push_back(KanjiNumeralSpan{
          .begin_node = i,
          .end_node = j,
          .digits = std::move(ascii_digits),
          .is_ichiban = false,
          .is_positional = true,
      });
    }
    i = j;
  }
  return spans;
}

}  // namespace kanji_numerals_internal

const KanjiNumeralSpan* FindPureKanjiNumeralSpanContaining(
    absl::Span<const KanjiNumeralSpan> spans, size_t node_index) {
  auto it = std::upper_bound(spans.begin(), spans.end(), node_index,
                             [](size_t idx, const KanjiNumeralSpan& span) {
                               return idx < span.begin_node;
                             });
  if (it == spans.begin()) return nullptr;
  --it;
  if (!it->is_ichiban && node_index >= it->begin_node &&
      node_index < it->end_node) {
    return &(*it);
  }
  return nullptr;
}

const KanjiNumeralSpan* FindKanjiNumeralSpanStartingAt(
    absl::Span<const KanjiNumeralSpan> spans, size_t node_index) {
  auto it = std::lower_bound(spans.begin(), spans.end(), node_index,
                             [](const KanjiNumeralSpan& span, size_t idx) {
                               return span.begin_node < idx;
                             });
  if (it != spans.end() && it->begin_node == node_index) {
    return &(*it);
  }
  return nullptr;
}

}  // namespace tenji
