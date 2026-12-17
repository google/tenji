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

#include <string>
#include <utility>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/log/log.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/str_join.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "tenji/tenji_mecari_lattice.h"

namespace tenji {
namespace {

using ::subako_nlp::MaxEntFeature;
using ::testing::ElementsAreArray;

TEST(TenjiWhitespaceFeatureExtractorTest, Basic) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(
      lattice.SetText("現在は、分かち書きは形態素解析に依存しています。"));

  std::vector<const MecariNode*> nodes;
  const auto add_node = [&](int begin, int end, absl::string_view pron) {
    auto* node = lattice.Insert(begin, end);
    node->set_pron(pron);
    nodes.push_back(node);
  };
  add_node(0, 2, "げんざい");    // 現在
  add_node(2, 3, "わ");          // は
  add_node(3, 4, "sil-m");       // 、
  add_node(4, 9, "わかちがき");  // 分かち書き
  add_node(9, 10, "わ");         // は
  add_node(10, 12, "けいたい");  // 形態
  add_node(12, 13, "そ");        // 素
  add_node(13, 15, "かいせき");  // 解析
  add_node(15, 16, "に");        // に
  add_node(16, 18, "いぞん");    // 依存
  add_node(18, 19, "し");        // し
  add_node(19, 20, "て");        // て
  add_node(20, 21, "い");        // い
  add_node(21, 23, "ます");      // ます
  add_node(23, 24, "sil-m");     // 。

  TenjiWhitespaceFeatureExtractor<MecariNode> extractor(/*version=*/1);
  std::vector<MaxEntFeature> features;
  ABSL_ASSERT_OK(extractor.ExtractFeatures(
      lattice.text(), nodes,
      /*node_index=*/5 /* 形態 */,
      /*subnode_index=*/0,
      /*subnode_begin=*/nodes[5]->surface_begin(lattice.text()), features));
  std::vector<std::string> feature_strings(features.begin(), features.end());
  LOG(INFO) << absl::StrJoin(feature_strings, "\n");
  EXPECT_THAT(
      feature_strings,
      ElementsAreArray({
          "CL4:ち_CL3:書",
          "CL4:ち_CL3:書_CL2:き",
          "CL4:ち_CL3:書_CL2:き_CL1:は",
          "CL4:ち_CL3:書_CL2:き_CL1:は_CR1:形",
          "CL4:ち_CL3:書_CL2:き_CL1:は_CR1:形_CR2:態",
          "CL4:ち_CL3:書_CL2:き_CL1:は_CR1:形_CR2:態_CR3:素",
          "CL4:ち_CL3:書_CL2:き_CL1:は_CR1:形_CR2:態_CR3:素_CR4:解",
          "CL3:書_CL2:き",
          "CL3:書_CL2:き_CL1:は",
          "CL3:書_CL2:き_CL1:は_CR1:形",
          "CL3:書_CL2:き_CL1:は_CR1:形_CR2:態",
          "CL3:書_CL2:き_CL1:は_CR1:形_CR2:態_CR3:素",
          "CL3:書_CL2:き_CL1:は_CR1:形_CR2:態_CR3:素_CR4:解",
          "CL2:き_CL1:は",
          "CL2:き_CL1:は_CR1:形",
          "CL2:き_CL1:は_CR1:形_CR2:態",
          "CL2:き_CL1:は_CR1:形_CR2:態_CR3:素",
          "CL2:き_CL1:は_CR1:形_CR2:態_CR3:素_CR4:解",
          "CL1:は_CR1:形",
          "CL1:は_CR1:形_CR2:態",
          "CL1:は_CR1:形_CR2:態_CR3:素",
          "CL1:は_CR1:形_CR2:態_CR3:素_CR4:解",
          "CR1:形_CR2:態",
          "CR1:形_CR2:態_CR3:素",
          "CR1:形_CR2:態_CR3:素_CR4:解",
          "CR2:態_CR3:素",
          "CR2:態_CR3:素_CR4:解",
          "CR3:素_CR4:解",
          "PL3:_PL2:わかちがき_PL1:わ_PR1:けいたい_PR2:そ_PR3:かいせき",
          "SL3:、_PL3:_SL2:分かち書き_PL2:わかちがき_SL1:は_PL1:わ_SR1:形態_"
          "PR1:けいたい_SR2:素_PR2:そ_SR3:解析_PR3:かいせき",
          "PL2:わかちがき_PL1:わ_PR1:けいたい_PR2:そ_PR3:かいせき",
          "SL2:分かち書き_PL2:わかちがき_SL1:は_PL1:わ_SR1:形態_PR1:けいたい_"
          "SR2:素_PR2:そ_SR3:解析_PR3:かいせき",
          "PL2:わかちがき_PL1:わ_PR1:けいたい_PR2:そ",
          "SL2:分かち書き_PL2:わかちがき_SL1:は_PL1:わ_SR1:形態_PR1:けいたい_"
          "SR2:素_PR2:そ",
          "PL2:わかちがき_PL1:わ_PR1:けいたい",
          "SL2:分かち書き_PL2:わかちがき_SL1:は_PL1:わ_SR1:形態_PR1:けいたい",
          "PL1:わ_PR1:けいたい_PR2:そ",
          "SL1:は_PL1:わ_SR1:形態_PR1:けいたい_SR2:素_PR2:そ",
          "PL1:わ_PR1:けいたい",
          "SL1:は_PL1:わ_SR1:形態_PR1:けいたい",
          "PR1:けいたい",
          "SR1:形態_PR1:けいたい",
      }));
}

TEST(TenjiWhitespaceFeatureExtractorTest, Subnodes) {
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
  std::vector<const MecariNode*> nodes = {&node};
  {
    TenjiWhitespaceFeatureExtractor<MecariNode> extractor(/*version=*/1);
    std::vector<MaxEntFeature> features;
    ABSL_ASSERT_OK(extractor.ExtractFeatures(lattice.text(), nodes,
                                             /*node_index=*/0,
                                             /*subnode_index=*/0,
                                             /*subnode_begin=*/0, features));
    std::vector<std::string> feature_strings(features.begin(), features.end());
    LOG(INFO) << absl::StrJoin(feature_strings, "\n");
    EXPECT_THAT(feature_strings,
                ElementsAreArray({
                    "CL1:_CR1:小",
                    "CL1:_CR1:小_CR2:野",
                    "CL1:_CR1:小_CR2:野_CR3:寺",
                    "CL1:_CR1:小_CR2:野_CR3:寺_CR4:吟",
                    "CR1:小_CR2:野",
                    "CR1:小_CR2:野_CR3:寺",
                    "CR1:小_CR2:野_CR3:寺_CR4:吟",
                    "CR2:野_CR3:寺",
                    "CR2:野_CR3:寺_CR4:吟",
                    "CR3:寺_CR4:吟",
                    "PL1:_PR1:おのでら_PR2:ぎんう",
                    "SL1:_PL1:_SR1:小野寺_PR1:おのでら_SR2:吟雲_PR2:ぎんう",
                    "PL1:_PR1:おのでら",
                    "SL1:_PL1:_SR1:小野寺_PR1:おのでら",
                    "PR1:おのでら",
                    "SR1:小野寺_PR1:おのでら",
                }));
  }
  {
    TenjiWhitespaceFeatureExtractor<MecariNode> extractor(/*version=*/1);
    std::vector<MaxEntFeature> features;
    ABSL_ASSERT_OK(extractor.ExtractFeatures(lattice.text(), nodes,
                                             /*node_index=*/0,
                                             /*subnode_index=*/1,
                                             /*subnode_begin=*/3, features));
    std::vector<std::string> feature_strings(features.begin(), features.end());
    LOG(INFO) << absl::StrJoin(feature_strings, "\n");
    EXPECT_THAT(
        feature_strings,
        ElementsAreArray({
            "CL4:_CL3:小",
            "CL4:_CL3:小_CL2:野",
            "CL4:_CL3:小_CL2:野_CL1:寺",
            "CL4:_CL3:小_CL2:野_CL1:寺_CR1:吟",
            "CL4:_CL3:小_CL2:野_CL1:寺_CR1:吟_CR2:雲",
            "CL4:_CL3:小_CL2:野_CL1:寺_CR1:吟_CR2:雲_CR3:",
            "CL3:小_CL2:野",
            "CL3:小_CL2:野_CL1:寺",
            "CL3:小_CL2:野_CL1:寺_CR1:吟",
            "CL3:小_CL2:野_CL1:寺_CR1:吟_CR2:雲",
            "CL3:小_CL2:野_CL1:寺_CR1:吟_CR2:雲_CR3:",
            "CL2:野_CL1:寺",
            "CL2:野_CL1:寺_CR1:吟",
            "CL2:野_CL1:寺_CR1:吟_CR2:雲",
            "CL2:野_CL1:寺_CR1:吟_CR2:雲_CR3:",
            "CL1:寺_CR1:吟",
            "CL1:寺_CR1:吟_CR2:雲",
            "CL1:寺_CR1:吟_CR2:雲_CR3:",
            "CR1:吟_CR2:雲",
            "CR1:吟_CR2:雲_CR3:",
            "CR2:雲_CR3:",
            "PL2:_PL1:おのでら_PR1:ぎんう_PR2:",
            "SL2:_PL2:_SL1:小野寺_PL1:おのでら_SR1:吟雲_PR1:ぎんう_SR2:_PR2:",
            "PL2:_PL1:おのでら_PR1:ぎんう",
            "SL2:_PL2:_SL1:小野寺_PL1:おのでら_SR1:吟雲_PR1:ぎんう",
            "PL1:おのでら_PR1:ぎんう_PR2:",
            "SL1:小野寺_PL1:おのでら_SR1:吟雲_PR1:ぎんう_SR2:_PR2:",
            "PL1:おのでら_PR1:ぎんう",
            "SL1:小野寺_PL1:おのでら_SR1:吟雲_PR1:ぎんう",
            "PR1:ぎんう",
            "SR1:吟雲_PR1:ぎんう",
        }));
  }
}

TEST(TenjiWhitespaceFeatureExtractorTest, KanjiNumeralEmitsNumFeature) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("五分"));
  MecariNode* node0 = lattice.Insert(0, 1);
  node0->set_pron("ご");
  MecariNode* node1 = lattice.Insert(1, 2);
  node1->set_pron("ふん");
  const std::vector<const MecariNode*> nodes = {node0, node1};

  TenjiWhitespaceFeatureExtractor<MecariNode> extractor(/*version=*/0);
  std::vector<MaxEntFeature> features;
  ABSL_ASSERT_OK(extractor.ExtractFeatures(
      lattice.text(), nodes, /*node_index=*/1, /*subnode_index=*/0,
      /*subnode_begin=*/1, features));
  std::vector<std::string> feature_strings(features.begin(), features.end());
  EXPECT_THAT(feature_strings,
              ::testing::Contains("SL1:<NUM>_PL1:<NUM>_SR1:分_PR1:ふん"));
  EXPECT_THAT(feature_strings, ::testing::Contains("PL1:<NUM>_PR1:ふん"));
}

TEST(TenjiWhitespaceFeatureExtractorTest, KanjiNumeralRightContextEmitsNum) {
  MecariLattice lattice;
  ABSL_ASSERT_OK(lattice.SetText("四月二十七日"));
  MecariNode* node0 = lattice.Insert(0, 1);  // 四
  node0->set_pron("し");
  MecariNode* node1 = lattice.Insert(1, 2);  // 月
  node1->set_pron("がつ");
  MecariNode* node2 = lattice.Insert(2, 5);  // 二十七
  for (const auto& [sp, pr] :
       std::vector<std::pair<absl::string_view, absl::string_view>>{
           {"二", "に"}, {"十", "じゅー"}, {"七", "しち"}}) {
    auto& sub = node2->subnodes.emplace_back();
    sub.set_spelling(sp);
    sub.set_pron(pr);
  }
  MecariNode* node3 = lattice.Insert(5, 6);  // 日
  node3->set_pron("にち");
  const std::vector<const MecariNode*> nodes = {node0, node1, node2, node3};

  TenjiWhitespaceFeatureExtractor<MecariNode> extractor(/*version=*/0);
  std::vector<MaxEntFeature> features;
  ABSL_ASSERT_OK(extractor.ExtractFeatures(
      lattice.text(), nodes, /*node_index=*/2, /*subnode_index=*/0,
      /*subnode_begin=*/2, features));
  std::vector<std::string> feature_strings(features.begin(), features.end());
  EXPECT_THAT(feature_strings,
              ::testing::Contains("SL1:月_PL1:がつ_SR1:<NUM>_PR1:<NUM>"));
  EXPECT_THAT(feature_strings, ::testing::Contains("PL1:がつ_PR1:<NUM>"));
}

}  // namespace
}  // namespace tenji
