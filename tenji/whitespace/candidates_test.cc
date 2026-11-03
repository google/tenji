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

#include "tenji/whitespace/candidates.h"

#include "absl/status/status_matchers.h"
#include "absl/types/span.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "tenji/tenji_mecari_lattice.h"

namespace tenji {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::testing::ElementsAreArray;

TEST(GetSubnodeTextOffsetsTest, TwoSubnodes) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("小野寺吟雲"));
  MecariNode& node = *lattice.Insert(0, lattice.text().size());
  {
    auto& subnode = node.subnodes.emplace_back();
    subnode.set_spelling("小野寺");
    subnode.set_pron("おのでら");
  }
  {
    auto& subnode = node.subnodes.emplace_back();
    subnode.set_spelling("吟雲");
    subnode.set_pron("ぎんう");
  }
  EXPECT_THAT(whitespace_internal::GetSubnodeTextOffsets(lattice.text(), node),
              IsOkAndHolds(ElementsAreArray({0, 3, 5})));
}

TEST(GetSubnodeTextOffsetsTest, TwoSubnodesWithSpace) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("小野寺 吟雲"));
  MecariNode& node = *lattice.Insert(0, lattice.text().size());
  {
    auto& subnode = node.subnodes.emplace_back();
    subnode.set_spelling("小野寺");
    subnode.set_pron("おのでら");
  }
  {
    auto& subnode = node.subnodes.emplace_back();
    subnode.set_spelling("吟雲");
    subnode.set_pron("ぎんう");
  }
  EXPECT_THAT(whitespace_internal::GetSubnodeTextOffsets(lattice.text(), node),
              IsOkAndHolds(ElementsAreArray({0, 4, 6})));
}

TEST(IsWhitespaceInsertionCandidateTest, Superscript) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("m³"));
  MecariNode& node_1 = *lattice.Insert(0, 1);
  node_1.subnodes.emplace_back().set_spelling("m");
  MecariNode& node_2 = *lattice.Insert(1, 2);
  node_2.subnodes.emplace_back().set_spelling("³");
  const MecariNode* const nodes[]{&node_1, &node_2};
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/1, /*subnode_index=*/0, /*subnode_begin=*/1),
              IsOkAndHolds(false));
}

TEST(IsWhitespaceInsertionCandidateTest, Subscript) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("B₂"));
  MecariNode& node_1 = *lattice.Insert(0, 1);
  node_1.subnodes.emplace_back().set_spelling("B");
  MecariNode& node_2 = *lattice.Insert(1, 2);
  node_2.subnodes.emplace_back().set_spelling("₂");
  const MecariNode* const nodes[]{&node_1, &node_2};
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/1, /*subnode_index=*/0, /*subnode_begin=*/1),
              IsOkAndHolds(false));
}

}  // namespace
}  // namespace tenji
