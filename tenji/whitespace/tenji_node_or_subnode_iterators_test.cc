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

#include "tenji/whitespace/tenji_node_or_subnode_iterators.h"

#include <iterator>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/status/status_matchers.h"
#include "gloop/util/gtl/iterator_range.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "tenji/tenji_mecari_lattice.h"

namespace tenji::whitespace_internal {
namespace {
using ::testing::ElementsAreArray;

static_assert(
    std::bidirectional_iterator<TenjiNodeOrSubNodeIterator<MecariNode>>);
static_assert(
    std::bidirectional_iterator<ReverseTenjiNodeOrSubNodeIterator<MecariNode>>);

TEST(TenjiNodeOrSubNodeIteratorTest, ForwardIteratorTest) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("123〒*"));
  MecariNode& node0 = *lattice.Insert(0, 3);
  {
    auto& subnode = node0.subnodes.emplace_back();
    subnode.set_pron("いち");
  }
  {
    auto& subnode = node0.subnodes.emplace_back();
    subnode.set_pron("に");
  }
  {
    auto& subnode = node0.subnodes.emplace_back();
    subnode.set_pron("さん");
  }
  MecariNode& node1 = *lattice.Insert(3, 4);
  {
    auto& subnode = node1.subnodes.emplace_back();
    subnode.set_spelling("郵便");
    subnode.set_pron("ゆーびん");
  }
  {
    auto& subnode = node1.subnodes.emplace_back();
    subnode.set_spelling("記号");
    subnode.set_pron("ばんごー");
  }
  MecariNode& node2 = *lattice.Insert(4, 5);
  std::vector<const MecariNode*> nodes = {&node0, &node1, &node2};
  std::vector<NodeOrSubNode<MecariNode>> expected{
      // Treated as a single node because it is a number.
      &node0,
      // Treated as two subnodes:
      NodeAndSubNode<MecariNode>{&node1, &node1.subnodes[0]},
      NodeAndSubNode<MecariNode>{&node1, &node1.subnodes[1]},
      // Treated as a single node because it does not have subnodes.
      &node2};
  auto range =
      gtl::make_range(TenjiNodeOrSubNodeIterator<MecariNode>(nodes, 0, 0),
                      TenjiNodeOrSubNodeIterator<MecariNode>::end(nodes));
  EXPECT_THAT(range, ElementsAreArray(expected));

  std::vector<NodeOrSubNode<MecariNode>> expected_reversed;
  absl::c_reverse_copy(expected, std::back_inserter(expected_reversed));
  EXPECT_THAT(gtl::make_range(
                  ReverseTenjiNodeOrSubNodeIterator<MecariNode>(range.end()),
                  ReverseTenjiNodeOrSubNodeIterator<MecariNode>(range.begin())),
              ElementsAreArray(expected_reversed));
}

TEST(TenjiNodeOrSubNodeIteratorTest, EmptyTest) {
  std::vector<const MecariNode*> nodes;
  auto range =
      gtl::make_range(TenjiNodeOrSubNodeIterator<MecariNode>(nodes, 0, 0),
                      TenjiNodeOrSubNodeIterator<MecariNode>::end(nodes));
  EXPECT_EQ(range.begin(), range.end());
}

TEST(TenjiNodeOrSubNodeIteratorTest, DefaultConstructorTest) {
  EXPECT_EQ(TenjiNodeOrSubNodeIterator<MecariNode>(),
            TenjiNodeOrSubNodeIterator<MecariNode>());
}

}  // namespace
}  // namespace tenji::whitespace_internal
