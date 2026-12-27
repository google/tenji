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

#ifndef TENJI_WHITESPACE_CANDIDATES_H_
#define TENJI_WHITESPACE_CANDIDATES_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "subako_nlp/unicode/unicode_string.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/kana_to_tenji.h"
#include "tenji/kanji_numerals.h"
#include "tenji/util.h"
#include "unicode/uchar.h"

namespace tenji {
namespace whitespace_internal {

// Returns the begin code point indices of the subnodes.
//
// The subnode begin positions exclude leading spaces in the node's surface.
//
// This is a heuristic based on `subnode.spelling`, and the alignment may fail.
// If the alignment fails, returns an empty vector.
// If the alignment succeeds, returns a vector of begin code point indices of
// the subnode surfaces, with an additional entry at the end that always equals
// `node.end()`.
template <typename MecariNodeT>
absl::StatusOr<absl::InlinedVector<uint32_t, 8>> GetSubnodeTextOffsets(
    const subako_nlp::UnicodeString& lattice_text, const MecariNodeT& node) {
  using MecariSubNodeT = typename MecariNodeT::value_type;
  absl::InlinedVector<uint32_t, 8> result;
  result.reserve(node.subnodes.size() + 1);
  if (node.subnodes.size() == 1) {
    // Fast path for a node with a single subnode.
    result.push_back(node.surface_begin(lattice_text));
    result.push_back(node.end());
    return result;
  }

  uint32_t current_offset = node.surface_begin(lattice_text);
  absl::string_view remaining_surface = node.surface();
  int current_subnode_index = 0;
  while (!remaining_surface.empty() &&
         current_subnode_index < node.subnodes.size()) {
    const MecariSubNodeT& subnode = node.subnodes[current_subnode_index];
    const absl::string_view subnode_spelling =
        subnode.spelling().empty() ? subnode.pron() : subnode.spelling();
    if (subnode_spelling.empty()) {
      ++current_subnode_index;
      result.push_back(current_offset);
      continue;
    }
    if (subnode_spelling[0] != ' ') {
      while (!remaining_surface.empty() && remaining_surface[0] == ' ') {
        remaining_surface.remove_prefix(1);
        ++current_offset;
      }
    }
    if (!absl::StartsWith(remaining_surface, subnode_spelling)) {
      // Alignment failed:
      result.clear();
      return result;
    }
    result.push_back(current_offset);
    remaining_surface.remove_prefix(subnode_spelling.size());
    ABSL_ASSIGN_OR_RETURN(const size_t subnode_cp_len,
                          subako_nlp::Utf8StrLen(subnode_spelling));
    current_offset += subnode_cp_len;
    ++current_subnode_index;
  }
  if (!remaining_surface.empty() ||
      current_subnode_index != node.subnodes.size() ||
      current_offset != node.end()) {
    // Alignment failed:
    result.clear();
    return result;
  }
  result.push_back(node.end());
  return result;
}

}  // namespace whitespace_internal

// Returns true if the given subnode is a candidate for inserting a space
// before it.
template <typename MecariNodeT>
absl::StatusOr<bool> IsWhitespaceInsertionCandidate(
    const subako_nlp::UnicodeString& text,
    absl::Span<const MecariNodeT* const> nodes, size_t node_index,
    size_t subnode_index, uint32_t subnode_begin,
    std::optional<absl::Span<const KanjiNumeralSpan>> kanji_numeral_spans =
        std::nullopt) {
  // Never insert a leading space or inspect past the end of `text`.
  if ((node_index == 0 && subnode_index == 0) || subnode_begin == 0 ||
      subnode_begin >= static_cast<uint32_t>(text.size())) {
    return false;
  }

  // Never insert a space inside a converted pure kanji numeral span (neither
  // between nodes nor between subnodes of a multi-subnode numeral such as
  // `十七` or `二十七`).
  {
    std::vector<KanjiNumeralSpan> computed_spans;
    absl::Span<const KanjiNumeralSpan> spans;
    if (kanji_numeral_spans.has_value()) {
      spans = *kanji_numeral_spans;
    } else {
      computed_spans = FindKanjiNumeralSpans<MecariNodeT>(text, nodes);
      spans = computed_spans;
    }
    if (const KanjiNumeralSpan* span =
            FindPureKanjiNumeralSpanContaining(spans, node_index);
        span != nullptr &&
        (node_index > span->begin_node || subnode_index > 0)) {
      return false;
    }
  }

  const MecariNodeT& node = *nodes[node_index];

  // We don't know much about nodes without subnodes, so skip whitespace
  // insertion for them.
  if (node.subnodes.empty()) return false;

  // If the code point before the subnode is a space, then we never want to
  // insert another space before it.
  const char32_t prev_cp = text.code_point(subnode_begin - 1);
  if (u_isUWhiteSpace(prev_cp)) return false;

  if (!IsSuperscriptOrSubscript(prev_cp) &&
      IsSuperscriptOrSubscript(text.code_point(subnode_begin))) {
    return false;
  }

  if (subnode_index == 0) {
    // If the node already has leading whitespace, then we never want to insert
    // another space before it.
    //
    // Unlike the `subnode_begin`-based check above, this check covers other
    // types of whitespace, such as line breaks. This is not necessary for
    // non-initial subnodes because ASCII space is the only whitespace character
    // that can appear in the node's surface.
    if (!node.leading_whitespace(text).empty()) return false;

    const MecariNodeT& prev_node = *nodes[node_index - 1];
    if (HasTrailingSpaceInTenji(prev_node.surface()) ||
        prev_node.surface() == "-") {
      return false;
    }
  }

  return true;
}

}  // namespace tenji

#endif  // TENJI_WHITESPACE_CANDIDATES_H_
