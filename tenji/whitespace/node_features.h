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

#ifndef TENJI_WHITESPACE_NODE_FEATURES_H_
#define TENJI_WHITESPACE_NODE_FEATURES_H_

#include <algorithm>
#include <array>
#include <cstddef>
#include <variant>

#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/gtl/iterator_range.h"
#include "mecari/base_japanese_node.h"
#include "mecari/special_prons.h"
#include "tenji/kanji_numerals.h"
#include "tenji/whitespace/tenji_node_or_subnode_iterators.h"

namespace tenji::whitespace_internal {

template <typename MecariNodeT>
absl::string_view PronValue(
    const NodeAndSubNode<MecariNodeT>& node_and_subnode) {
  const auto& [node, subnode] = node_and_subnode;
  return mecari::IsSpecialPron(subnode->pron()) ? absl::string_view{}
                                                : subnode->pron();
}

template <typename MecariNodeT>
absl::string_view PronValue(const MecariNodeT* node) {
  return IsNumericNodeSurface(node->surface()) ? "<NUM>" : "";
}

inline absl::string_view PronValue(KanjiNumeralNode) { return "<NUM>"; }

template <typename MecariNodeT>
absl::string_view PronValue(const NodeOrSubNode<MecariNodeT>& node_or_subnode) {
  return std::visit([](const auto& value) { return PronValue(value); },
                    node_or_subnode);
}

template <typename MecariNodeT>
absl::string_view SpellingValue(
    const NodeAndSubNode<MecariNodeT>& node_and_subnode) {
  return mecari::GetJapaneseSubNodeSpellingOrPron(*node_and_subnode.node,
                                                  *node_and_subnode.subnode);
}

template <typename MecariNodeT>
absl::string_view SpellingValue(const MecariNodeT* node) {
  return IsNumericNodeSurface(node->surface()) ? "<NUM>" : node->surface();
}

inline absl::string_view SpellingValue(KanjiNumeralNode) { return "<NUM>"; }

template <typename MecariNodeT>
absl::string_view SpellingValue(
    const NodeOrSubNode<MecariNodeT>& node_or_subnode) {
  return std::visit([](const auto& value) { return SpellingValue(value); },
                    node_or_subnode);
}

template <size_t N, typename Fn, typename RangeType>
std::array<absl::string_view, N> GetSubNodesRangeValues(const RangeType& range,
                                                        Fn&& fn) {
  std::array<absl::string_view, N> result;
  size_t count = 0;
  for (auto&& subnode_or_node : range) {
    result[count++] = fn(subnode_or_node);
    if (count == N) break;
  }
  while (count != N) result[count++] = {};
  return result;
}

template <size_t N, typename RangeType>
std::array<absl::string_view, N> GetSubNodesRangePronValues(
    const RangeType& range) {
  return GetSubNodesRangeValues<N>(range, [](const auto& node_or_subnode) {
    return PronValue(node_or_subnode);
  });
}

template <size_t N, typename RangeType>
std::array<absl::string_view, N> GetSubNodesRangeSpellingValues(
    const RangeType& range) {
  return GetSubNodesRangeValues<N>(range, [](const auto& node_or_subnode) {
    return SpellingValue(node_or_subnode);
  });
}

template <size_t N, typename MecariNodeT>
std::array<absl::string_view, N> GetLeftProns(
    absl::Span<const MecariNodeT* const> nodes, size_t node_index,
    size_t subnode_index,
    absl::Span<const KanjiNumeralSpan> kanji_numeral_spans = {}) {
  auto begin =
      TenjiNodeOrSubNodeIterator<MecariNodeT>(nodes, 0, 0, kanji_numeral_spans);
  auto end = TenjiNodeOrSubNodeIterator<MecariNodeT>(
      nodes, node_index, subnode_index, kanji_numeral_spans);
  auto range = gtl::make_range(
      ReverseTenjiNodeOrSubNodeIterator<MecariNodeT>(std::move(end)),
      ReverseTenjiNodeOrSubNodeIterator<MecariNodeT>(std::move(begin)));
  return GetSubNodesRangePronValues<N>(range);
}

template <size_t N, typename MecariNodeT>
std::array<absl::string_view, N> GetRightProns(
    absl::Span<const MecariNodeT* const> nodes, size_t node_index,
    size_t subnode_index,
    absl::Span<const KanjiNumeralSpan> kanji_numeral_spans = {}) {
  auto begin = TenjiNodeOrSubNodeIterator<MecariNodeT>(
      nodes, node_index, subnode_index, kanji_numeral_spans);
  auto end =
      TenjiNodeOrSubNodeIterator<MecariNodeT>::end(nodes, kanji_numeral_spans);
  return GetSubNodesRangePronValues<N>(
      gtl::make_range(std::move(begin), std::move(end)));
}

template <size_t N, typename MecariNodeT>
std::array<absl::string_view, N> GetLeftSubnodeSpellings(
    absl::Span<const MecariNodeT* const> nodes, size_t node_index,
    size_t subnode_index,
    absl::Span<const KanjiNumeralSpan> kanji_numeral_spans = {}) {
  auto begin =
      TenjiNodeOrSubNodeIterator<MecariNodeT>(nodes, 0, 0, kanji_numeral_spans);
  auto end = TenjiNodeOrSubNodeIterator<MecariNodeT>(
      nodes, node_index, subnode_index, kanji_numeral_spans);
  auto range = gtl::make_range(
      ReverseTenjiNodeOrSubNodeIterator<MecariNodeT>(std::move(end)),
      ReverseTenjiNodeOrSubNodeIterator<MecariNodeT>(std::move(begin)));
  return GetSubNodesRangeSpellingValues<N>(range);
}

template <size_t N, typename MecariNodeT>
std::array<absl::string_view, N> GetRightSubnodeSpellings(
    absl::Span<const MecariNodeT* const> nodes, size_t node_index,
    size_t subnode_index,
    absl::Span<const KanjiNumeralSpan> kanji_numeral_spans = {}) {
  auto begin = TenjiNodeOrSubNodeIterator<MecariNodeT>(
      nodes, node_index, subnode_index, kanji_numeral_spans);
  auto end =
      TenjiNodeOrSubNodeIterator<MecariNodeT>::end(nodes, kanji_numeral_spans);
  return GetSubNodesRangeSpellingValues<N>(
      gtl::make_range(std::move(begin), std::move(end)));
}

}  // namespace tenji::whitespace_internal

#endif  // TENJI_WHITESPACE_NODE_FEATURES_H_
