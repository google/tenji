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
#include "tenji/kanji_numerals.h"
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

TEST(GetSubnodeTextOffsetsTest, LeadingEmptySubnode) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("東京"));
  MecariNode& node = *lattice.Insert(0, lattice.text().size());
  node.subnodes.emplace_back();
  {
    auto& subnode = node.subnodes.emplace_back();
    subnode.set_spelling("東京");
    subnode.set_pron("とーきょー");
  }
  EXPECT_THAT(whitespace_internal::GetSubnodeTextOffsets(lattice.text(), node),
              IsOkAndHolds(ElementsAreArray({0, 0, 2})));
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

TEST(IsWhitespaceInsertionCandidateTest, InsideKanjiNumeralSpan) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("十九世紀"));
  MecariNode& node0 = *lattice.Insert(0, 1);
  node0.set_pron("じゅー");
  MecariNode& node1 = *lattice.Insert(1, 2);
  node1.set_pron("きゅー");
  MecariNode& node2 = *lattice.Insert(2, 4);
  node2.set_pron("せいき");
  const MecariNode* const nodes[]{&node0, &node1, &node2};
  const KanjiNumeralSpan spans[]{{0, 2, "19", false}};
  // Boundary inside `十九` is not a candidate (both with explicit spans and
  // when computing spans on demand).
  EXPECT_THAT(
      IsWhitespaceInsertionCandidate(
          lattice.text(), absl::Span<const MecariNode* const>(nodes),
          /*node_index=*/1, /*subnode_index=*/0, /*subnode_begin=*/1, spans),
      IsOkAndHolds(false));
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/1, /*subnode_index=*/0, /*subnode_begin=*/1),
              IsOkAndHolds(false));
  // Boundary after `十九` before `世紀` is still a candidate.
  EXPECT_THAT(
      IsWhitespaceInsertionCandidate(
          lattice.text(), absl::Span<const MecariNode* const>(nodes),
          /*node_index=*/2, /*subnode_index=*/0, /*subnode_begin=*/2, spans),
      IsOkAndHolds(true));
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/2, /*subnode_index=*/0, /*subnode_begin=*/2),
              IsOkAndHolds(true));
}

TEST(IsWhitespaceInsertionCandidateTest, InsideMultiSubnodeKanjiNumeral) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("四月二十七日"));
  MecariNode& node0 = *lattice.Insert(0, 1);  // 四
  node0.set_pron("し");
  MecariNode& node1 = *lattice.Insert(1, 2);  // 月
  node1.set_pron("がつ");
  MecariNode& node2 = *lattice.Insert(2, 5);  // 二十七
  {
    auto& sub = node2.subnodes.emplace_back();
    sub.set_spelling("二");
    sub.set_pron("に");
  }
  {
    auto& sub = node2.subnodes.emplace_back();
    sub.set_spelling("十");
    sub.set_pron("じゅー");
  }
  {
    auto& sub = node2.subnodes.emplace_back();
    sub.set_spelling("七");
    sub.set_pron("しち");
  }
  MecariNode& node3 = *lattice.Insert(5, 6);  // 日
  node3.set_pron("にち");
  const MecariNode* const nodes[]{&node0, &node1, &node2, &node3};
  const KanjiNumeralSpan spans[]{{0, 1, "4", false, true},
                                 {2, 3, "27", false, false}};
  // Boundary before `二十七` is a candidate, but subnode boundaries inside
  // `二十七` are not candidates.
  EXPECT_THAT(
      IsWhitespaceInsertionCandidate(
          lattice.text(), absl::Span<const MecariNode* const>(nodes),
          /*node_index=*/2, /*subnode_index=*/0, /*subnode_begin=*/2, spans),
      IsOkAndHolds(true));
  EXPECT_THAT(
      IsWhitespaceInsertionCandidate(
          lattice.text(), absl::Span<const MecariNode* const>(nodes),
          /*node_index=*/2, /*subnode_index=*/1, /*subnode_begin=*/3, spans),
      IsOkAndHolds(false));
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/2, /*subnode_index=*/2, /*subnode_begin=*/4),
              IsOkAndHolds(false));
}

TEST(IsWhitespaceInsertionCandidateTest, SubnodeBeginAtOrPastTextEnd) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("あ"));
  MecariNode& node = *lattice.Insert(0, lattice.text().size());
  {
    auto& sub = node.subnodes.emplace_back();
    sub.set_pron("あ");
  }
  {
    auto& sub = node.subnodes.emplace_back();
    sub.set_pron("sil");
  }
  const MecariNode* const nodes[]{&node};
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/0, /*subnode_index=*/1, /*subnode_begin=*/1),
              IsOkAndHolds(false));
  EXPECT_THAT(IsWhitespaceInsertionCandidate(
                  lattice.text(), absl::Span<const MecariNode* const>(nodes),
                  /*node_index=*/0, /*subnode_index=*/1, /*subnode_begin=*/2),
              IsOkAndHolds(false));
}

}  // namespace
}  // namespace tenji
