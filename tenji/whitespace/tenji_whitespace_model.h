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

#ifndef TENJI_WHITESPACE_TENJI_WHITESPACE_MODEL_H_
#define TENJI_WHITESPACE_TENJI_WHITESPACE_MODEL_H_

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/base/attributes.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/util/status/ret_check.h"
#include "subako_nlp/maxent/maxent_classifier.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "subako_nlp/unicode/unicode_string.h"
#include "tenji/kanji_numerals.h"
#include "tenji/special_case_replacements.h"
#include "tenji/whitespace/tenji_whitespace_feature_extractor.h"
#include "tenji/whitespace/tenji_whitespace_model_data.lite.fbs.h"

namespace tenji {
namespace whitespace_internal {
constexpr absl::string_view kWhitespaceModelKey = "InsertSpace";
constexpr absl::string_view kWhitespaceModelPositiveLabel = "Yes";
constexpr absl::string_view kWhitespaceModelNegativeLabel = "No";
}  // namespace whitespace_internal

template <typename MecariNodeT>
class TenjiWhitespaceModel {
 public:
  static absl::StatusOr<TenjiWhitespaceModel> Create(
      const TenjiWhitespaceModelDataFb& data ABSL_ATTRIBUTE_LIFETIME_BOUND) {
    RET_CHECK(data.maxent_classifier() != nullptr);
    ABSL_ASSIGN_OR_RETURN(auto maxent_classifier,
                          subako_nlp::MaxEntClassifier::Create(
                              data.maxent_classifier_nested_root()));
    return TenjiWhitespaceModel(
        std::move(maxent_classifier),
        TenjiWhitespaceFeatureExtractor<MecariNodeT>(data.version()));
  }

  // Returns whether a space should be inserted before the node at `node_index`
  // in the given Mecari path.
  // If `features_buf` is given, it will be used internally to store the
  // features used for classification.
  //
  // `subnode_begin` is the begin code point index of the subnode surface in
  // `text`.
  absl::StatusOr<bool> ShouldInsertSpaceBeforeNode(
      const subako_nlp::UnicodeString& text,
      absl::Span<const MecariNodeT* const> nodes, size_t node_index,
      size_t subnode_index, size_t subnode_begin,
      std::vector<subako_nlp::MaxEntFeature>* features_buf = nullptr,
      std::string* diagnostics = nullptr,
      std::optional<absl::Span<const KanjiNumeralSpan>> kanji_numeral_spans =
          std::nullopt) const {
    if (node_index > 0 && subnode_index == 0 &&
        internal::SpecialCaseReplacementRequiresSpaceAfter(
            nodes[node_index - 1]->surface())) {
      if (diagnostics != nullptr) {
        *diagnostics = "Special case replacement requires a space.";
      }
      return true;
    }

    std::vector<subako_nlp::MaxEntFeature> owned_features;
    if (features_buf == nullptr) {
      features_buf = &owned_features;
    } else {
      features_buf->clear();
    }
    ABSL_RETURN_IF_ERROR(feature_extractor_.ExtractFeatures(
        text, nodes, node_index, subnode_index, subnode_begin, *features_buf,
        kanji_numeral_spans));
    if (diagnostics != nullptr) {
      *diagnostics = classifier_.GetDiagnostics(
          whitespace_internal::kWhitespaceModelKey, *features_buf);
    }
    return classifier_.Classify(whitespace_internal::kWhitespaceModelKey,
                                *features_buf) ==
           whitespace_internal::kWhitespaceModelPositiveLabel;
  }

 private:
  TenjiWhitespaceModel(
      subako_nlp::MaxEntClassifier&& classifier,
      TenjiWhitespaceFeatureExtractor<MecariNodeT>&& feature_extractor)
      : classifier_(std::move(classifier)),
        feature_extractor_(std::move(feature_extractor)) {}

  subako_nlp::MaxEntClassifier classifier_;
  TenjiWhitespaceFeatureExtractor<MecariNodeT> feature_extractor_;
};
}  // namespace tenji

#endif  // TENJI_WHITESPACE_TENJI_WHITESPACE_MODEL_H_
