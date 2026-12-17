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

#ifndef TENJI_WHITESPACE_TENJI_WHITESPACE_FEATURE_EXTRACTOR_H_
#define TENJI_WHITESPACE_TENJI_WHITESPACE_FEATURE_EXTRACTOR_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "subako_nlp/unicode/unicode_string.h"
#include "tenji/kanji_numerals.h"
#include "tenji/whitespace/code_point_features.h"
#include "tenji/whitespace/node_features.h"

namespace tenji {
namespace whitespace_internal {

bool IsEmptyFeature(const subako_nlp::MaxEntFeature& feature);
bool IsNonEmptyFeature(const subako_nlp::MaxEntFeature& feature);

// Removes all the leading/trailing empty features except one from each end.
absl::Span<subako_nlp::MaxEntFeature> TrimEmptyFeatures(
    absl::Span<subako_nlp::MaxEntFeature> span);

}  // namespace whitespace_internal

template <typename MecariNodeT>
class TenjiWhitespaceFeatureExtractor {
 public:
  explicit TenjiWhitespaceFeatureExtractor(uint32_t version)
      : version_(version) {}

  // Populates `out` with features for deciding whether a space should be
  // inserted before the node at `node_index` in `nodes`.
  //
  // `subnode_begin` is the begin code point index of the subnode surface in
  // `text`.
  absl::Status ExtractFeatures(const subako_nlp::UnicodeString& text,
                               absl::Span<const MecariNodeT* const> nodes,
                               size_t node_index, size_t subnode_index,
                               size_t subnode_begin,
                               std::vector<subako_nlp::MaxEntFeature>& out,
                               std::optional<absl::Span<const KanjiNumeralSpan>>
                                   kanji_numeral_spans = std::nullopt) const;

 private:
  const uint32_t version_;
};

template <typename MecariNodeT>
absl::Status TenjiWhitespaceFeatureExtractor<MecariNodeT>::ExtractFeatures(
    const subako_nlp::UnicodeString& text,
    absl::Span<const MecariNodeT* const> nodes, size_t node_index,
    size_t subnode_index, size_t subnode_begin,
    std::vector<subako_nlp::MaxEntFeature>& out,
    std::optional<absl::Span<const KanjiNumeralSpan>> kanji_numeral_spans)
    const {
  using ::subako_nlp::MakeMaxEntFeature;
  using ::subako_nlp::MaxEntFeature;
  using ::tenji::whitespace_internal::IsEmptyFeature;

  if (node_index >= nodes.size()) {
    return absl::InvalidArgumentError(
        "Node index is out of range of the nodes span.");
  }
  out.clear();

  std::vector<KanjiNumeralSpan> owned_kanji_spans;
  absl::Span<const KanjiNumeralSpan> effective_kanji_spans;
  if (kanji_numeral_spans.has_value()) {
    effective_kanji_spans = *kanji_numeral_spans;
  } else {
    owned_kanji_spans = FindKanjiNumeralSpans<MecariNodeT>(text, nodes);
    effective_kanji_spans = owned_kanji_spans;
  }

  // The maximum number of features that can be extracted.
  // Calculated empirically based on the test fixtures.
  constexpr size_t kMaxNumFeatures = 42;
  out.reserve(kMaxNumFeatures);

  // Code point n-grams:
  {
    std::array<MaxEntFeature, 8> codepoint_features =
        whitespace_internal::CodePointFeatures</*Left=*/4,
                                               /*Right=*/4>(text,
                                                            subnode_begin);
    absl::Span<MaxEntFeature> trimmed_codepoint_features =
        whitespace_internal::TrimEmptyFeatures(
            absl::MakeSpan(codepoint_features));
    if (trimmed_codepoint_features.size() > 1) {
      for (size_t begin = 0; begin < trimmed_codepoint_features.size() - 1;
           ++begin) {
        for (size_t end = begin + 2; end <= trimmed_codepoint_features.size();
             ++end) {
          out.push_back(MakeMaxEntFeature(
              trimmed_codepoint_features.subspan(begin, end - begin)));
        }
      }
    }
  }

  // Node n-grams (prons and/or spellings):

  // Collect pronunciations and spellings of the nodes/subnodes to the left of
  // the boundary.
  constexpr size_t kNumLeftSubnodes = 3;
  std::array<MaxEntFeature, kNumLeftSubnodes> left_pron_features;
  std::array<MaxEntFeature, kNumLeftSubnodes> left_spelling_features;
  {
    constexpr std::array<absl::string_view, kNumLeftSubnodes> kFeatureNames = {
        "PL1", "PL2", "PL3"};
    const std::array<absl::string_view, kNumLeftSubnodes> left_prons =
        whitespace_internal::GetLeftProns<kNumLeftSubnodes>(
            nodes, node_index, subnode_index, effective_kanji_spans);
    for (std::size_t i = 0; i < kNumLeftSubnodes; ++i) {
      left_pron_features[i] =
          MaxEntFeature{{{kFeatureNames[i], left_prons[i]}}};
    }
  }
  {
    constexpr std::array<absl::string_view, kNumLeftSubnodes> kFeatureNames = {
        "SL1", "SL2", "SL3"};
    const std::array<absl::string_view, kNumLeftSubnodes> left_spellings =
        whitespace_internal::GetLeftSubnodeSpellings<kNumLeftSubnodes>(
            nodes, node_index, subnode_index, effective_kanji_spans);
    for (std::size_t i = 0; i < kNumLeftSubnodes; ++i) {
      left_spelling_features[i] =
          MaxEntFeature{{{kFeatureNames[i], left_spellings[i]}}};
    }
  }

  // Collect pronunciations and spellings of the nodes/subnodes to the right of
  // the boundary.
  constexpr std::size_t kNumRightSubnodes = 3;
  std::array<MaxEntFeature, kNumRightSubnodes> right_pron_features;
  std::array<MaxEntFeature, kNumRightSubnodes> right_spelling_features;
  {
    constexpr std::array<absl::string_view, kNumRightSubnodes> kFeatureNames = {
        "PR1", "PR2", "PR3"};
    const std::array<absl::string_view, kNumRightSubnodes> right_prons =
        whitespace_internal::GetRightProns<kNumRightSubnodes>(
            nodes, node_index, subnode_index, effective_kanji_spans);
    for (std::size_t i = 0; i < kNumRightSubnodes; ++i) {
      right_pron_features[i] =
          MaxEntFeature{{{kFeatureNames[i], right_prons[i]}}};
    }
  }
  {
    constexpr std::array<absl::string_view, kNumRightSubnodes> kFeatureNames = {
        "SR1", "SR2", "SR3"};
    const std::array<absl::string_view, kNumRightSubnodes> right_spellings =
        whitespace_internal::GetRightSubnodeSpellings<kNumRightSubnodes>(
            nodes, node_index, subnode_index, effective_kanji_spans);
    for (std::size_t i = 0; i < kNumRightSubnodes; ++i) {
      right_spelling_features[i] =
          MaxEntFeature{{{kFeatureNames[i], right_spellings[i]}}};
    }
  }

  // Build n-grams for pronunciations, spellings, and their combinations,
  // with various context widths:
  MaxEntFeature prons[kNumLeftSubnodes + kNumRightSubnodes];
  MaxEntFeature spellings_and_prons[kNumLeftSubnodes + kNumRightSubnodes];
  for (size_t i = 0; i < kNumLeftSubnodes; ++i) {
    const size_t j = kNumLeftSubnodes - i - 1;
    prons[i] = left_pron_features[j];
    spellings_and_prons[i] =
        MakeMaxEntFeature({left_spelling_features[j], left_pron_features[j]});
  }
  for (size_t i = 0; i < kNumRightSubnodes; ++i) {
    prons[i + kNumLeftSubnodes] = right_pron_features[i];
    spellings_and_prons[i + kNumLeftSubnodes] =
        MakeMaxEntFeature({right_spelling_features[i], right_pron_features[i]});
  }

  constexpr std::pair<int, int> kContextWidths[] = {
      {3, 3}, {2, 3}, {2, 2}, {2, 1}, {1, 2}, {1, 1}, {0, 1},
  };
  for (const auto& [left, right] : kContextWidths) {
    const size_t begin = kNumLeftSubnodes - left;
    if (left > 1 && IsEmptyFeature(spellings_and_prons[begin]) &&
        IsEmptyFeature(spellings_and_prons[begin + 1])) {
      // The first 2 features are empty, skip this context combination
      // because it's not useful (same information as a smaller context).
      continue;
    }
    const size_t end = kNumLeftSubnodes + right;
    if (right > 1 && IsEmptyFeature(spellings_and_prons[end - 1]) &&
        IsEmptyFeature(spellings_and_prons[end - 2])) {
      // The last 2 features are empty, skip this context combination
      // because it's not useful (same information as a smaller context).
      continue;
    }

    out.push_back(
        MakeMaxEntFeature(absl::MakeSpan(prons).subspan(begin, end - begin)));
    out.push_back(MakeMaxEntFeature(
        absl::MakeSpan(spellings_and_prons).subspan(begin, end - begin)));
  }

  return absl::OkStatus();
}

}  // namespace tenji

#endif  // TENJI_WHITESPACE_TENJI_WHITESPACE_FEATURE_EXTRACTOR_H_
