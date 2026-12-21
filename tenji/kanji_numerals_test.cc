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

#include "tenji/kanji_numerals.h"

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "tenji/tenji_mecari_lattice.h"

namespace tenji {
namespace {

using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Optional;

std::vector<KanjiNumeralSpan> FindSpans(
    absl::string_view text,
    const std::vector<std::pair<absl::string_view, absl::string_view>>&
        surface_prons) {
  MecariLattice lattice;
  CHECK_OK(lattice.SetText(text));
  std::vector<const MecariNode*> nodes;
  size_t cp_pos = 0;
  for (const auto& [surface, pron] : surface_prons) {
    // Skip any leading spaces in `text`.
    size_t ws_begin = cp_pos;
    while (cp_pos < lattice.text().size() &&
           lattice.text().code_point(cp_pos) == U' ') {
      ++cp_pos;
    }
    size_t surf_cps = 0;
    size_t byte_len = 0;
    while (byte_len < surface.size()) {
      byte_len += lattice.text().utf8_code_point(cp_pos + surf_cps).size();
      ++surf_cps;
    }
    MecariNode* node = lattice.Insert(ws_begin, cp_pos, cp_pos + surf_cps);
    node->set_pron(pron);
    nodes.push_back(node);
    cp_pos += surf_cps;
  }
  return FindKanjiNumeralSpans<MecariNode>(lattice.text(), nodes);
}

TEST(ParseSubMyriadKanjiNumeralTest, ValidPlaceValues) {
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("十"), Optional(10));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("十九"), Optional(19));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("十四"), Optional(14));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("二十"), Optional(20));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("二十四"), Optional(24));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("百"), Optional(100));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("三百五十五"), Optional(355));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("千"), Optional(1000));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("三千"), Optional(3000));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("二千二十六"), Optional(2026));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("千九百四十五"), Optional(1945));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("弐千参百四拾五"), Optional(2345));
  EXPECT_THAT(ParseSubMyriadKanjiNumeral("壱拾"), Optional(10));
}

TEST(ParseSubMyriadKanjiNumeralTest, RejectsInvalid) {
  EXPECT_EQ(ParseSubMyriadKanjiNumeral(""), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("五"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("一九四五"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("一二百"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("五六百"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("百千"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("十十"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("百二三"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("百〇五"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("〇十"), std::nullopt);
  EXPECT_EQ(ParseSubMyriadKanjiNumeral("一万"), std::nullopt);
}

TEST(FindKanjiNumeralSpansTest, Issue3Examples) {
  EXPECT_THAT(FindSpans("五人", {{"五", "ご"}, {"人", "にん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "5", false, true}));
  EXPECT_THAT(FindSpans("一九世紀",
                        {{"一", "いち"}, {"九", "きゅー"}, {"世紀", "せいき"}}),
              ElementsAre(KanjiNumeralSpan{0, 2, "19", false, true}));
  EXPECT_THAT(
      FindSpans("十九世紀",
                {{"十", "じゅー"}, {"九", "きゅー"}, {"世紀", "せいき"}}),
      ElementsAre(KanjiNumeralSpan{0, 2, "19", false, false}));
  EXPECT_THAT(FindSpans("三百五十五", {{"三百", "さんびゃく"},
                                       {"五", "ご"},
                                       {"十", "じゅー"},
                                       {"五", "ご"}}),
              ElementsAre(KanjiNumeralSpan{0, 4, "355", false, false}));
  EXPECT_THAT(
      FindSpans(
          "一九四五年",
          {{"一", "いち"}, {"九", "く"}, {"四五", "しご"}, {"年", "ねん"}}),
      ElementsAre(KanjiNumeralSpan{0, 3, "1945", false, true}));
  EXPECT_THAT(
      FindSpans("三割五分",
                {{"三", "さん"}, {"割", "わり"}, {"五", "ご"}, {"分", "ぶ"}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "3", false, true},
                  KanjiNumeralSpan{2, 3, "5", false, true}));
  EXPECT_THAT(
      FindSpans("五分五分",
                {{"五", "ご"}, {"分", "ぶ"}, {"五", "ご"}, {"分", "ぶ"}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "5", false, true},
                  KanjiNumeralSpan{2, 3, "5", false, true}));
  EXPECT_THAT(FindSpans("一番目", {{"一番", "いちばん"}, {"目", "め"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "1", true, false}));
  EXPECT_THAT(FindSpans("一番乗り", {{"一番", "いちばん"}, {"乗り", "のり"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "1", true, false}));
  EXPECT_THAT(FindSpans("一番速い", {{"一番", "いちばん"}, {"速い", "はやい"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("一番 目", {{"一番", "いちばん"}, {"目", "め"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("一番手がかかる", {{"一番", "いちばん"},
                                           {"手", "て"},
                                           {"が", "が"},
                                           {"かかる", "かかる"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("一番", {{"一番", "いちばん"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一番目", {{"一番", "いっち"}, {"目", "め"}}),
              IsEmpty());
}

TEST(FindKanjiNumeralSpansTest, DatesAndCountersExceptions) {
  EXPECT_THAT(FindSpans("三日", {{"三", "みっ"}, {"日", "か"}}), IsEmpty());
  EXPECT_THAT(FindSpans("十日", {{"十", "とー"}, {"日", "か"}}), IsEmpty());
  EXPECT_THAT(FindSpans("十日", {{"十", "じゅー"}, {"日", "か"}}), IsEmpty());
  EXPECT_THAT(FindSpans("二十日", {{"二十", "はつ"}, {"日", "か"}}), IsEmpty());
  EXPECT_THAT(FindSpans("二十日", {{"二十", "にじゅー"}, {"日", "か"}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpans("一〇日", {{"一", "いち"}, {"〇", "ぜろ"}, {"日", "か"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("〇七日", {{"〇", "ぜろ"}, {"七", "なな"}, {"日", "か"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("十日間", {{"十", "じゅー"}, {"日間", "かかん"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("二十日間", {{"二十", "にじゅー"}, {"日間", "かかん"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("六日", {{"六", "ろく"}, {"日", "か"}}), IsEmpty());
  EXPECT_THAT(FindSpans("二十歳", {{"二十", "はたち"}, {"歳", "さい"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("二十歳", {{"二十歳", "はたち"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一つ", {{"一", "ひと"}, {"つ", "つ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一人", {{"一人", "ひとり"}}), IsEmpty());
  EXPECT_THAT(FindSpans("二人", {{"二人", "ふたり"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一般", {{"一般", "いっぱん"}}), IsEmpty());
  EXPECT_THAT(FindSpans("統一", {{"統一", "とーいつ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("万一", {{"万一", "まんいち"}}), IsEmpty());
  EXPECT_THAT(FindSpans("五月雨", {{"五月雨", "さみだれ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("四日市市", {{"四日市", "よっかいち"}, {"市", "し"}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpans("四日市市",
                {{"四", "よっ"}, {"日", "か"}, {"市", "いち"}, {"市", "し"}}),
      IsEmpty());

  // Exception to the exception: 十四日 and 二十四日 (including 日間) become
  // numbers.
  EXPECT_THAT(
      FindSpans("十四日", {{"十", "じゅー"}, {"四", "よっ"}, {"日", "か"}}),
      ElementsAre(KanjiNumeralSpan{0, 2, "14", false, false}));
  EXPECT_THAT(
      FindSpans("二十四日",
                {{"二", "に"}, {"十", "じゅー"}, {"四", "よっ"}, {"日", "か"}}),
      ElementsAre(KanjiNumeralSpan{0, 3, "24", false, false}));
  EXPECT_THAT(FindSpans("十四日間",
                        {{"十", "じゅー"}, {"四", "よっ"}, {"日間", "かかん"}}),
              ElementsAre(KanjiNumeralSpan{0, 2, "14", false, false}));
  EXPECT_THAT(
      FindSpans(
          "二十四日間",
          {{"二", "に"}, {"十", "じゅー"}, {"四", "よっ"}, {"日間", "かかん"}}),
      ElementsAre(KanjiNumeralSpan{0, 3, "24", false, false}));
  EXPECT_THAT(FindSpans("四月", {{"四", "し"}, {"月", "がつ"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "4", false, true}));
  EXPECT_THAT(FindSpans("四人", {{"四", "よ"}, {"人", "にん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "4", false, true}));
}

TEST(FindKanjiNumeralSpansTest, MultiSubnodeNumeralsAndSuffixes) {
  // Multi-subnode `十七` and `二十七` (from special_numbers.ltsv) join
  // place-value runs cleanly, while mismatched `二七` (spelling `二十七`) does
  // not.
  {
    MecariLattice lattice;
    CHECK_OK(lattice.SetText("四月二十七日"));
    MecariNode* n0 = lattice.Insert(0, 0, 1);  // 四
    n0->set_pron("し");
    MecariNode* n1 = lattice.Insert(1, 1, 2);  // 月
    n1->set_pron("がつ");
    MecariNode* n2 = lattice.Insert(2, 2, 5);  // 二十七
    for (const auto& [sp, pr] :
         std::vector<std::pair<absl::string_view, absl::string_view>>{
             {"二", "に"}, {"十", "じゅー"}, {"七", "しち"}}) {
      auto& sub = n2->subnodes.emplace_back();
      sub.set_spelling(sp);
      sub.set_pron(pr);
    }
    MecariNode* n3 = lattice.Insert(5, 5, 6);  // 日
    n3->set_pron("にち");
    EXPECT_THAT(
        FindKanjiNumeralSpans<MecariNode>(lattice.text(), {n0, n1, n2, n3}),
        ElementsAre(KanjiNumeralSpan{0, 1, "4", false, true},
                    KanjiNumeralSpan{2, 3, "27", false, false}));
  }
  {
    MecariLattice lattice;
    CHECK_OK(lattice.SetText("百十七"));
    MecariNode* n0 = lattice.Insert(0, 0, 1);  // 百
    n0->set_pron("ひゃく");
    MecariNode* n1 = lattice.Insert(1, 1, 3);  // 十七
    for (const auto& [sp, pr] :
         std::vector<std::pair<absl::string_view, absl::string_view>>{
             {"十", "じゅー"}, {"七", "しち"}}) {
      auto& sub = n1->subnodes.emplace_back();
      sub.set_spelling(sp);
      sub.set_pron(pr);
    }
    EXPECT_THAT(FindKanjiNumeralSpans<MecariNode>(lattice.text(), {n0, n1}),
                ElementsAre(KanjiNumeralSpan{0, 2, "117", false, false}));
  }
  {
    // `二七` with spellings `二`+`十`+`七` != `二七` must stay in kana.
    MecariLattice lattice;
    CHECK_OK(lattice.SetText("二七"));
    MecariNode* n0 = lattice.Insert(0, 0, 2);
    for (const auto& [sp, pr] :
         std::vector<std::pair<absl::string_view, absl::string_view>>{
             {"二", "に"}, {"十", "じゅー"}, {"七", "しち"}}) {
      auto& sub = n0->subnodes.emplace_back();
      sub.set_spelling(sp);
      sub.set_pron(pr);
    }
    EXPECT_THAT(FindKanjiNumeralSpans<MecariNode>(lattice.text(), {n0}),
                IsEmpty());
  }
  {
    // Multi-subnode `数十人` after `百` must suppress conversion of `百`.
    MecariLattice lattice;
    CHECK_OK(lattice.SetText("百数十人"));
    MecariNode* n0 = lattice.Insert(0, 0, 1);  // 百
    n0->set_pron("ひゃく");
    MecariNode* n1 = lattice.Insert(1, 1, 4);  // 数十人
    for (const auto& [sp, pr] :
         std::vector<std::pair<absl::string_view, absl::string_view>>{
             {"数", "すー"}, {"十", "じゅー"}, {"人", "にん"}}) {
      auto& sub = n1->subnodes.emplace_back();
      sub.set_spelling(sp);
      sub.set_pron(pr);
    }
    EXPECT_THAT(FindKanjiNumeralSpans<MecariNode>(lattice.text(), {n0, n1}),
                IsEmpty());
  }
  {
    // Multi-subnode positional-only node inside a multi-node positional run
    // must not be converted.
    MecariLattice lattice;
    CHECK_OK(lattice.SetText("一二三"));
    MecariNode* n0 = lattice.Insert(0, 0, 2);  // 一二 (2 subnodes)
    for (const auto& [sp, pr] :
         std::vector<std::pair<absl::string_view, absl::string_view>>{
             {"一", "いち"}, {"二", "に"}}) {
      auto& sub = n0->subnodes.emplace_back();
      sub.set_spelling(sp);
      sub.set_pron(pr);
    }
    MecariNode* n1 = lattice.Insert(2, 2, 3);  // 三
    n1->set_pron("さん");
    EXPECT_THAT(FindKanjiNumeralSpans<MecariNode>(lattice.text(), {n0, n1}),
                IsEmpty());
  }
  {
    // Node with empty subnodes is safely ignored.
    MecariLattice lattice;
    CHECK_OK(lattice.SetText("五人"));
    MecariNode* n0 = lattice.Insert(0, 0, 1);  // 五 with no subnodes
    MecariNode* n1 = lattice.Insert(1, 1, 2);  // 人
    n1->set_pron("にん");
    EXPECT_THAT(FindKanjiNumeralSpans<MecariNode>(lattice.text(), {n0, n1}),
                IsEmpty());
  }
}

TEST(FindKanjiNumeralSpansTest, EdgeCases) {
  EXPECT_THAT(FindSpans("", {}), IsEmpty());
  // Mixed Arabic + kanji power stays untouched.
  EXPECT_THAT(
      FindSpans("3千万", {{"3", "さん"}, {"千", "ぜん"}, {"万", "まん"}}),
      IsEmpty());
  // Indefinite quantifier + power stays in kana.
  EXPECT_THAT(
      FindSpans("幾百人", {{"幾", "いく"}, {"百", "ひゃく"}, {"人", "にん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("何百人", {{"何", "なん"}, {"百", "びゃく"}, {"人", "にん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("数十人", {{"数", "すー"}, {"十", "じゅー"}, {"人", "にん"}}),
      IsEmpty());
  // Pure kanji + myriad power converts sub-myriad prefix only.
  EXPECT_THAT(
      FindSpans("一万円", {{"一", "いち"}, {"万", "まん"}, {"円", "えん"}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "1", false, true}));
  EXPECT_THAT(FindSpans("三千万", {{"三千", "さんぜん"}, {"万", "まん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "3000", false, false}));
  // Kun'yomi inside a place-value or multi-node positional run stays in kana.
  EXPECT_THAT(
      FindSpans("百八つ", {{"百", "ひゃく"}, {"八", "やっ"}, {"つ", "つ"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("百七つ", {{"百", "ひゃく"}, {"七", "なな"}, {"つ", "つ"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("百四つ", {{"百", "ひゃく"}, {"四", "よ"}, {"つ", "つ"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("百千", {{"百", "ひゃく"}, {"千", "せん"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一二三", {{"一", "ひ"}, {"二", "ふ"}, {"三", "み"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("三四子", {{"三", "み"}, {"四", "よ"}, {"子", "こ"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("一二", {{"一", "ひと"}, {"二", "ふた"}}), IsEmpty());
  // Circle marks (`まる`), approximate suffixes, iteration marks, and single
  // multi-digit lexicon entries stay in kana.
  EXPECT_THAT(
      FindSpans("〇〇さん", {{"〇", "まる"}, {"〇", "まる"}, {"さん", "さん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("十数人", {{"十", "じゅー"}, {"数", "すー"}, {"人", "にん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("十余年", {{"十", "じゅー"}, {"余", "よ"}, {"年", "ねん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("百余名", {{"百", "ひゃく"}, {"余", "よ"}, {"名", "めい"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("千余人", {{"千", "せん"}, {"余人", "よじん"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("十余日", {{"十", "じゅー"}, {"余日", "よじつ"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("四重", {{"四", "よ"}, {"重", "え"}}), IsEmpty());
  EXPECT_THAT(FindSpans("四月", {{"四", "よ"}, {"月", "つき"}}), IsEmpty());
  EXPECT_THAT(FindSpans("七月", {{"七", "なな"}, {"月", "つき"}}), IsEmpty());
  EXPECT_THAT(FindSpans("七不思議", {{"七", "なな"}, {"不思議", "ふしぎ"}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpans(
          "七転び八起き",
          {{"七", "なな"}, {"転び", "ころび"}, {"八", "や"}, {"起き", "おき"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("三々五々",
                {{"三", "さん"}, {"々", "さん"}, {"五", "ご"}, {"々", "ご"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("九九", {{"九九", "くく"}}), IsEmpty());
  EXPECT_THAT(FindSpans("七五三", {{"七五三", "しめ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一二三", {{"一二三", "ひふみ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("九十九", {{"九十九", "つくも"}}), IsEmpty());
  EXPECT_THAT(FindSpans("八百", {{"八百", "やお"}}), IsEmpty());
  EXPECT_THAT(FindSpans("四ツ谷", {{"四", "よ"}, {"ツ", "つ"}, {"谷", "たに"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("四ッ谷", {{"四", "よ"}, {"ッ", "つ"}, {"谷", "たに"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("七つ", {{"七", "なな"}, {"つ", "つ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("七ツ屋", {{"七", "なな"}, {"ツ", "つ"}, {"屋", "や"}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpans("七ッ森", {{"七", "なな"}, {"ッ", "っ"}, {"森", "もり"}}),
      IsEmpty());
  // Leading zero preserved in positional digit run.
  EXPECT_THAT(FindSpans("〇三", {{"〇", "ぜろ"}, {"三", "さん"}}),
              ElementsAre(KanjiNumeralSpan{0, 2, "03", false, true}));
  // Whitespace splits consecutive kanji numeral nodes.
  EXPECT_THAT(FindSpans("三 五", {{"三", "さん"}, {"五", "ご"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "3", false, true},
                          KanjiNumeralSpan{1, 2, "5", false, true}));
  // Lexicalized `一番` immediately after a numeral node is not split into `1`
  // (avoids emitting `20` + `1ばんめ` = `201ばんめ`).
  EXPECT_THAT(
      FindSpans("二十一番目",
                {{"二十", "にじゅー"}, {"一番", "いちばん"}, {"目", "め"}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "20", false, false}));
}

TEST(FindKanjiNumeralSpansTest, ElongatedDigitProns) {
  // Elongated on'yomi digit readings in Tenji (にい, しい, ごお, くー).
  EXPECT_THAT(FindSpans("二〇二六年", {{"二", "に"},
                                       {"〇", "ぜろ"},
                                       {"二", "にい"},
                                       {"六", "ろく"},
                                       {"年", "ねん"}}),
              ElementsAre(KanjiNumeralSpan{0, 4, "2026", false, true}));
  EXPECT_THAT(
      FindSpans(
          "二四五九",
          {{"二", "にい"}, {"四", "しい"}, {"五", "ごお"}, {"九", "くー"}}),
      ElementsAre(KanjiNumeralSpan{0, 4, "2459", false, true}));
  EXPECT_THAT(FindSpans("二六", {{"二", "にい"}, {"六", "ろく"}}),
              ElementsAre(KanjiNumeralSpan{0, 2, "26", false, true}));
  EXPECT_THAT(
      FindSpans(
          "一九二六年",
          {{"一", "いち"}, {"九", "く"}, {"二六", "にいろく"}, {"年", "ねん"}}),
      ElementsAre(KanjiNumeralSpan{0, 3, "1926", false, true}));
  EXPECT_THAT(FindSpans("五人", {{"五", "ごお"}, {"人", "にん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "5", false, true}));

  // Non-Tenji elongated forms and elongated kun'yomi readings stay in kana.
  EXPECT_THAT(
      FindSpans("二四五", {{"二", "にー"}, {"四", "しー"}, {"五", "ごー"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans(
          "一二三四",
          {{"一", "ひい"}, {"二", "ふう"}, {"三", "みい"}, {"四", "よー"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("六八", {{"六", "むう"}, {"八", "やあ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("十", {{"十", "とお"}}), IsEmpty());
}

TEST(FindKanjiNumeralSpansTest, LookupHelpers) {
  const std::vector<KanjiNumeralSpan> spans = {
      {0, 2, "19", false, false},
      {3, 4, "1", true, false},
      {5, 8, "355", false, false},
  };
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 0), &spans[0]);
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 1), &spans[0]);
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 2), nullptr);
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 3),
            nullptr);  // is_ichiban
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 4), nullptr);
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 5), &spans[2]);
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 7), &spans[2]);
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(spans, 8), nullptr);

  EXPECT_EQ(FindKanjiNumeralSpanStartingAt(spans, 0), &spans[0]);
  EXPECT_EQ(FindKanjiNumeralSpanStartingAt(spans, 1), nullptr);
  EXPECT_EQ(FindKanjiNumeralSpanStartingAt(spans, 3), &spans[1]);
  EXPECT_EQ(FindKanjiNumeralSpanStartingAt(spans, 5), &spans[2]);
  EXPECT_EQ(FindKanjiNumeralSpanStartingAt(spans, 6), nullptr);

  const std::vector<KanjiNumeralSpan> empty_spans;
  EXPECT_EQ(FindPureKanjiNumeralSpanContaining(empty_spans, 0), nullptr);
  EXPECT_EQ(FindKanjiNumeralSpanStartingAt(empty_spans, 0), nullptr);
}

}  // namespace
}  // namespace tenji
