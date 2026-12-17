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

#include "tenji/whitespace/node_features.h"

#include <vector>

#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "tenji/kanji_numerals.h"
#include "tenji/tenji_mecari_lattice.h"

namespace tenji::whitespace_internal {
namespace {
using ::testing::ElementsAreArray;

TEST(NodeFeaturesTest, Basic) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("あ、あ"));
  const auto add_node = [&](int begin, int end, absl::string_view pron) {
    auto* node = lattice.Insert(begin, end);
    node->set_pron(pron);
    return node;
  };
  MecariNode* node_a = add_node(0, 1, "あ");
  MecariNode* node_sil = add_node(1, 2, "sil-m");
  MecariNode* node_a2 = add_node(2, 3, "あ");
  std::vector<const MecariNode*> nodes = {node_a, node_sil, node_a2};
  EXPECT_THAT((GetLeftSubnodeSpellings<3, MecariNode>(nodes, 1, 0)),
              ElementsAreArray({"あ", "", ""}));
  EXPECT_THAT((GetRightSubnodeSpellings<3, MecariNode>(nodes, 1, 0)),
              ElementsAreArray({"、", "あ", ""}));
}

TEST(NodeFeaturesTest, Subnode) {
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
  std::vector<const MecariNode*> nodes = {&node};
  EXPECT_THAT((GetRightSubnodeSpellings<3, MecariNode>(nodes, 0, 0)),
              ElementsAreArray({"小野寺", "吟雲", ""}));
  EXPECT_THAT((GetRightSubnodeSpellings<3, MecariNode>(nodes, 0, 1)),
              ElementsAreArray({"吟雲", "", ""}));
}

TEST(NodeFeaturesTest, KanjiNumeralSpan) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("十九世紀"));
  MecariNode* node0 = lattice.Insert(0, 1);
  node0->set_pron("じゅー");
  MecariNode* node1 = lattice.Insert(1, 2);
  node1->set_pron("きゅー");
  MecariNode* node2 = lattice.Insert(2, 4);
  node2->set_pron("せいき");
  const std::vector<const MecariNode*> nodes = {node0, node1, node2};
  const std::vector<KanjiNumeralSpan> spans = {{0, 2, "19", false}};
  EXPECT_THAT((GetLeftProns<3, MecariNode>(nodes, 2, 0, spans)),
              ElementsAreArray({"<NUM>", "", ""}));
  EXPECT_THAT((GetLeftSubnodeSpellings<3, MecariNode>(nodes, 2, 0, spans)),
              ElementsAreArray({"<NUM>", "", ""}));
}

}  // namespace
}  // namespace tenji::whitespace_internal
