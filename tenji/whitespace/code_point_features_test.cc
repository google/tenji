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

#include "tenji/whitespace/code_point_features.h"

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "subako_nlp/unicode/unicode_string.h"

namespace tenji::whitespace_internal {
namespace {

using ::subako_nlp::MaxEntFeature;
using ::subako_nlp::UnicodeString;
using ::testing::ElementsAre;

TEST(CodePointFeaturesTest, Basic) {
  ABSL_ASSERT_OK_AND_ASSIGN(
      const UnicodeString text,
      UnicodeString::FromUTF8(
          "現在は、分かち書きは形態素解析に依存しています。"));

  EXPECT_THAT(
      (CodePointFeatures</*Left=*/2, /*Right=*/2>(text,
                                                  /*focus_index=*/0)),
      ElementsAre(MaxEntFeature{{{"CL2", ""}}}, MaxEntFeature{{{"CL1", ""}}},
                  MaxEntFeature{{{"CR1", "現"}}},
                  MaxEntFeature{{{"CR2", "在"}}}));
  EXPECT_THAT(
      (CodePointFeatures</*Left=*/2, /*Right=*/2>(text,
                                                  /*focus_index=*/10 /* 形 */)),
      ElementsAre(
          MaxEntFeature{{{"CL2", "き"}}}, MaxEntFeature{{{"CL1", "は"}}},
          MaxEntFeature{{{"CR1", "形"}}}, MaxEntFeature{{{"CR2", "態"}}}));
  EXPECT_THAT(
      (CodePointFeatures</*Left=*/2, /*Right=*/2>(text, text.size() - 1)),
      ElementsAre(
          MaxEntFeature{{{"CL2", "ま"}}}, MaxEntFeature{{{"CL1", "す"}}},
          MaxEntFeature{{{"CR1", "。"}}}, MaxEntFeature{{{"CR2", ""}}}));
}

}  // namespace
}  // namespace tenji::whitespace_internal
