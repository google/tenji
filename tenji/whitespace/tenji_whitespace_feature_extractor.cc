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

#include "tenji/whitespace/tenji_whitespace_feature_extractor.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

#include "absl/algorithm/container.h"
#include "absl/types/span.h"
#include "subako_nlp/maxent/maxent_feature.h"

namespace tenji {
namespace whitespace_internal {
namespace {
using ::subako_nlp::MaxEntFeature;
using ::subako_nlp::MaxEntFeaturePart;
}  // namespace

bool IsEmptyFeature(const subako_nlp::MaxEntFeature& feature) {
  return absl::c_all_of(feature.parts, [](const MaxEntFeaturePart& part) {
    return part.value().empty();
  });
}

bool IsNonEmptyFeature(const MaxEntFeature& feature) {
  return !IsEmptyFeature(feature);
}

absl::Span<MaxEntFeature> TrimEmptyFeatures(absl::Span<MaxEntFeature> span) {
  const size_t empty_prefix_len =
      std::distance(span.begin(), absl::c_find_if(span, IsNonEmptyFeature));
  if (empty_prefix_len > 1) span.remove_prefix(empty_prefix_len - 1);

  const size_t empty_suffix_len = std::distance(
      span.rbegin(),
      std::find_if(span.rbegin(), span.rend(), IsNonEmptyFeature));
  if (empty_suffix_len > 1) span.remove_suffix(empty_suffix_len - 1);
  return span;
}

}  // namespace whitespace_internal
}  // namespace tenji
