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

#ifndef TENJI_WHITESPACE_CODE_POINT_FEATURES_H_
#define TENJI_WHITESPACE_CODE_POINT_FEATURES_H_

#include <algorithm>
#include <array>
#include <cstddef>

#include "absl/strings/string_view.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "subako_nlp/unicode/unicode_string.h"

namespace tenji::whitespace_internal {

constexpr size_t kLeftFeatureNamesSize = 4;
constexpr std::array<absl::string_view, kLeftFeatureNamesSize>
    kLeftFeatureNames = {"CL1", "CL2", "CL3", "CL4"};
constexpr size_t kRightFeatureNamesSize = 4;
constexpr std::array<absl::string_view, kRightFeatureNamesSize>
    kRightFeatureNames = {"CR1", "CR2", "CR3", "CR4"};

template <size_t N, bool Reverse = false>
void LeftCodePointFeatures(const subako_nlp::UnicodeString& text, int end,
                           subako_nlp::MaxEntFeature* out) {
  static_assert(N <= kLeftFeatureNamesSize, "N too large");
  const size_t n = std::min<size_t>(end, N);
  for (size_t i = 0; i < n; ++i) {
    const size_t out_index = Reverse ? (N - 1) - i : i;
    out[out_index].parts.push_back(
        {kLeftFeatureNames[i], text.utf8_code_point(end - i - 1)});
  }
  for (size_t i = n; i < N; ++i) {
    const size_t out_index = Reverse ? (N - 1) - i : i;
    out[out_index].parts.push_back({kLeftFeatureNames[i], {}});
  }
}

template <size_t N>
void RightCodePointFeatures(const subako_nlp::UnicodeString& text, int begin,
                            subako_nlp::MaxEntFeature* out) {
  static_assert(N <= kRightFeatureNamesSize, "N too large");
  std::array<subako_nlp::MaxEntFeature, N> result;
  const size_t n = std::min<size_t>(text.size() - begin, N);
  for (size_t i = 0; i < n; ++i) {
    out[i].parts.push_back(
        {kRightFeatureNames[i], text.utf8_code_point(begin + i)});
  }
  for (size_t i = n; i < N; ++i) {
    out[i].parts.push_back({kRightFeatureNames[i], {}});
  }
}

template <size_t Left, size_t Right, size_t Size = Left + Right>
std::array<subako_nlp::MaxEntFeature, Size> CodePointFeatures(
    const subako_nlp::UnicodeString& text, size_t focus_index) {
  std::array<subako_nlp::MaxEntFeature, Size> out;
  LeftCodePointFeatures<Left, /*Reverse=*/true>(text, /*end=*/focus_index,
                                                out.data());
  RightCodePointFeatures<Right>(text, /*begin=*/focus_index, out.data() + Left);
  return out;
}

}  // namespace tenji::whitespace_internal

#endif  // TENJI_WHITESPACE_CODE_POINT_FEATURES_H_
