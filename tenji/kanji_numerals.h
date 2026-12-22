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

#ifndef TENJI_KANJI_NUMERALS_H_
#define TENJI_KANJI_NUMERALS_H_

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/semiotic/japanese_semiotic_type.h"
#include "subako_nlp/unicode/unicode_string.h"

namespace tenji {

// Represents a contiguous range of Mecari nodes `[begin_node, end_node)` that
// should be transcribed using Braille digits (or `1ばん` for ordinal `一番`).
struct KanjiNumeralSpan {
  size_t begin_node = 0;
  size_t end_node = 0;
  // ASCII digits string (e.g. "5", "19", "355", "1945", "14", "24").
  // When `is_ichiban` is true, this is "1" and the node outputs "1ばん".
  std::string digits;
  // True when a single `一番` (`いちばん`) node is used in a numeric/ordinal
  // context (e.g. `一番目`, `一番乗り`) rather than adverbially (`一番速い`).
  bool is_ichiban = false;
  // True when each kanji character maps 1:1 to a decimal digit (e.g. `五`,
  // `一九`, `一九四五`), as opposed to place-value numerals (`十九`,
  // `二千三百`) whose characters include powers (`十`/`百`/`千`).
  bool is_positional = false;

  bool operator==(const KanjiNumeralSpan& other) const = default;
};

namespace kanji_numerals_internal {

struct NodeView {
  absl::string_view surface;
  // Pronunciation of the first subnode, or empty if `subnodes` is empty.
  absl::string_view first_pron;
  // Pronunciation of the last subnode, or empty if `subnodes` is empty.
  absl::string_view last_pron;
  mecari::JapaneseSemioticType semiotic_type =
      mecari::JapaneseSemioticType::NONE;
  bool has_single_subnode = false;
  // True when `semiotic_type == NONE`, `subnodes.size() > 1`, every subnode has
  // a non-empty spelling whose concatenation equals `surface`, and every
  // `(spelling, pron)` pair is a valid place-value kanji numeral piece (e.g.
  // `十七` -> `十/じゅー` + `七/しち`, `二十七` -> `二/に` + `十/じゅー` +
  // `七/しち`).
  bool has_valid_place_value_subnodes = false;
  bool has_leading_whitespace = false;
};

bool IsValidPlaceValuePiece(absl::string_view surface, absl::string_view pron);

std::vector<KanjiNumeralSpan> FindKanjiNumeralSpansFromNodeViews(
    absl::Span<const NodeView> nodes);

}  // namespace kanji_numerals_internal

// Parses a sub-myriad place-value kanji numeral containing at least one power
// (`十`, `拾`, `百`, `千`) into an integer in `[1, 9999]`, e.g. `十九` -> 19,
// `三百五十五` -> 355. Returns `std::nullopt` if `surface` is not a valid
// sub-myriad place-value kanji numeral.
std::optional<int> ParseSubMyriadKanjiNumeral(absl::string_view surface);

// Finds all non-overlapping, sorted kanji numeral spans in `nodes` that should
// be transcribed as Braille numbers.
template <typename MecariNodeT>
std::vector<KanjiNumeralSpan> FindKanjiNumeralSpans(
    const subako_nlp::UnicodeString& text,
    absl::Span<const MecariNodeT* const> nodes) {
  absl::InlinedVector<kanji_numerals_internal::NodeView, 32> views;
  views.reserve(nodes.size());
  for (const MecariNodeT* node : nodes) {
    const bool has_single = node->subnodes.size() == 1;
    bool has_valid_place_value_subnodes = false;
    if (node->semiotic_type == mecari::JapaneseSemioticType::NONE &&
        node->subnodes.size() > 1) {
      absl::string_view remaining = node->surface();
      bool all_match = true;
      for (const auto& subnode : node->subnodes) {
        const absl::string_view spelling = subnode.spelling();
        if (spelling.empty() || !absl::StartsWith(remaining, spelling) ||
            !kanji_numerals_internal::IsValidPlaceValuePiece(spelling,
                                                             subnode.pron())) {
          all_match = false;
          break;
        }
        remaining.remove_prefix(spelling.size());
      }
      has_valid_place_value_subnodes = all_match && remaining.empty();
    }
    views.push_back(kanji_numerals_internal::NodeView{
        .surface = node->surface(),
        .first_pron = node->subnodes.empty() ? absl::string_view{}
                                             : node->subnodes.front().pron(),
        .last_pron = node->subnodes.empty() ? absl::string_view{}
                                            : node->subnodes.back().pron(),
        .semiotic_type = node->semiotic_type,
        .has_single_subnode = has_single,
        .has_valid_place_value_subnodes = has_valid_place_value_subnodes,
        .has_leading_whitespace = !node->leading_whitespace(text).empty(),
    });
  }
  return kanji_numerals_internal::FindKanjiNumeralSpansFromNodeViews(views);
}

// Returns a pointer to the pure kanji numeral span (`!is_ichiban`) that
// contains `node_index`, or `nullptr` if none does.
// Requires: `spans` is sorted by `begin_node` and non-overlapping.
const KanjiNumeralSpan* FindPureKanjiNumeralSpanContaining(
    absl::Span<const KanjiNumeralSpan> spans, size_t node_index);

// Returns a pointer to the span (including ordinal `一番`) starting at
// `node_index`, or `nullptr` if none does.
// Requires: `spans` is sorted by `begin_node` and non-overlapping.
const KanjiNumeralSpan* FindKanjiNumeralSpanStartingAt(
    absl::Span<const KanjiNumeralSpan> spans, size_t node_index);

}  // namespace tenji

#endif  // TENJI_KANJI_NUMERALS_H_
