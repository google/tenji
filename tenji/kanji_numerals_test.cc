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
#include "mecari/semiotic/japanese_semiotic_type.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "tenji/tenji_mecari_lattice.h"

namespace tenji {
namespace {

using ::mecari::JapaneseSemioticType;
using ::testing::ElementsAre;
using ::testing::IsEmpty;
using ::testing::Optional;

struct TestNodeSpec {
  absl::string_view surface;
  std::vector<absl::string_view> prons;
  JapaneseSemioticType semiotic_type = JapaneseSemioticType::NONE;
  std::vector<absl::string_view> spellings = {};
};

std::vector<KanjiNumeralSpan> FindSpansFromSpecs(
    absl::string_view text, const std::vector<TestNodeSpec>& specs) {
  MecariLattice lattice;
  CHECK_OK(lattice.SetText(text));
  std::vector<const MecariNode*> nodes;
  size_t cp_pos = 0;
  for (const TestNodeSpec& spec : specs) {
    size_t ws_begin = cp_pos;
    while (cp_pos < lattice.text().size() &&
           lattice.text().code_point(cp_pos) == U' ') {
      ++cp_pos;
    }
    size_t surf_cps = 0;
    size_t byte_len = 0;
    while (byte_len < spec.surface.size()) {
      byte_len += lattice.text().utf8_code_point(cp_pos + surf_cps).size();
      ++surf_cps;
    }
    MecariNode* node = lattice.Insert(ws_begin, cp_pos, cp_pos + surf_cps);
    CHECK_EQ(node->surface(), spec.surface);
    node->semiotic_type = spec.semiotic_type;
    if (spec.spellings.empty()) {
      for (absl::string_view pron : spec.prons) {
        node->add_pron(pron);
      }
    } else {
      CHECK_EQ(spec.spellings.size(), spec.prons.size());
      for (size_t k = 0; k < spec.prons.size(); ++k) {
        auto& sub = node->subnodes.emplace_back();
        sub.set_spelling(spec.spellings[k]);
        sub.set_pron(spec.prons[k]);
      }
    }
    nodes.push_back(node);
    cp_pos += surf_cps;
  }
  return FindKanjiNumeralSpans<MecariNode>(lattice.text(), nodes);
}

std::vector<KanjiNumeralSpan> FindSpans(
    absl::string_view text,
    const std::vector<std::pair<absl::string_view, absl::string_view>>&
        surface_prons) {
  std::vector<TestNodeSpec> specs;
  specs.reserve(surface_prons.size());
  for (const auto& [surface, pron] : surface_prons) {
    specs.push_back(TestNodeSpec{surface, {pron}, JapaneseSemioticType::NONE});
  }
  return FindSpansFromSpecs(text, specs);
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

TEST(FindKanjiNumeralSpansTest, SemioticKanjiNodes) {
  // Single semiotic INTEGER and DIGITS* nodes populated by Mecari.
  EXPECT_THAT(
      FindSpansFromSpecs("五人", {{"五", {"ご"}, JapaneseSemioticType::INTEGER},
                                  {"人", {"にん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "5", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "一九世紀",
          {{"一九", {"じゅー", "きゅー"}, JapaneseSemioticType::INTEGER},
           {"世紀", {"せいき"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "19", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "十九世紀",
          {{"十九", {"じゅー", "きゅー"}, JapaneseSemioticType::INTEGER},
           {"世紀", {"せいき"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "19", false, false}));
  EXPECT_THAT(
      FindSpansFromSpecs("三百五十五", {{"三百五十五",
                                         {"さんびゃく", "ご", "じゅー", "ご"},
                                         JapaneseSemioticType::INTEGER}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "355", false, false}));
  EXPECT_THAT(
      FindSpansFromSpecs("一九四五年",
                         {{"一九四五",
                           {"せん", "きゅーひゃく", "よん", "じゅー", "ご"},
                           JapaneseSemioticType::INTEGER},
                          {"年", {"ねん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "1945", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("二〇二六年", {{"二〇二六",
                                         {"にせん", "に", "じゅー", "ろく"},
                                         JapaneseSemioticType::INTEGER},
                                        {"年", {"ねん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "2026", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("二〇二六年", {{"二〇二六",
                                         {"にー", "ぜろ", "にー", "ろく"},
                                         JapaneseSemioticType::DIGITS},
                                        {"年", {"ねん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "2026", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("二〇二六年", {{"二〇二六",
                                         {"にー", "れい", "にー", "ろく"},
                                         JapaneseSemioticType::DIGITS_ZERO_REI},
                                        {"年", {"ねん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "2026", false, true}));
  EXPECT_THAT(FindSpansFromSpecs("二〇二六年",
                                 {{"二〇二六",
                                   {"にー", "まる", "にー", "ろく"},
                                   JapaneseSemioticType::DIGITS_ZERO_MARU},
                                  {"年", {"ねん"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "2026", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "〇三", {{"〇三", {"ぜろ", "さん"}, JapaneseSemioticType::DIGITS}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "03", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "〇三",
          {{"〇三", {"まる", "さん"}, JapaneseSemioticType::DIGITS_ZERO_MARU}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "03", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "〇〇", {{"〇〇", {"ぜろ", "ぜろ"}, JapaneseSemioticType::DIGITS}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "00", false, true}));
  EXPECT_THAT(FindSpansFromSpecs(
                  "〇度", {{"〇", {"ぜろ"}, JapaneseSemioticType::INTEGER},
                           {"度", {"ど"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "0", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "〇度", {{"〇", {"れい"}, JapaneseSemioticType::DIGITS_ZERO_REI},
                   {"度", {"ど"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "0", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "四月二十七日",
          {{"四", {"し"}, JapaneseSemioticType::INTEGER},
           {"月", {"がつ"}},
           {"二十七", {"に", "じゅー", "しち"}, JapaneseSemioticType::INTEGER},
           {"日", {"にち"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "4", false, true},
                  KanjiNumeralSpan{2, 3, "27", false, false}));
  EXPECT_THAT(FindSpansFromSpecs(
                  "十四日",
                  {{"十四", {"じゅー", "よっ"}, JapaneseSemioticType::INTEGER},
                   {"日", {"か"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "14", false, false}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "二十四日",
          {{"二十四", {"に", "じゅー", "よっ"}, JapaneseSemioticType::INTEGER},
           {"日", {"か"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "24", false, false}));
  EXPECT_THAT(FindSpansFromSpecs(
                  "十四日間",
                  {{"十四", {"じゅー", "よっ"}, JapaneseSemioticType::INTEGER},
                   {"日間", {"かかん"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "14", false, false}));
  EXPECT_THAT(
      FindSpansFromSpecs(
          "二十四日間",
          {{"二十四", {"に", "じゅー", "よっ"}, JapaneseSemioticType::INTEGER},
           {"日間", {"かかん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "24", false, false}));
  EXPECT_THAT(
      FindSpansFromSpecs("四人", {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"人", {"にん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "4", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("四円", {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"円", {"えん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "4", false, true}));
  EXPECT_THAT(FindSpansFromSpecs(
                  "一万円", {{"一", {"いち"}, JapaneseSemioticType::INTEGER},
                             {"万", {"まん"}},
                             {"円", {"えん"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "1", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("三千万",
                         {{"三千", {"さんぜん"}, JapaneseSemioticType::INTEGER},
                          {"万", {"まん"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "3000", false, false}));
}

TEST(FindKanjiNumeralSpansTest, SemioticKanjiDecimals) {
  EXPECT_THAT(
      FindSpansFromSpecs(
          "一・五",
          {{"一・五", {"いっ", "てん", "ご"}, JapaneseSemioticType::DECIMAL}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "1.5", false, true}));
  EXPECT_THAT(FindSpansFromSpecs("六十六・五",
                                 {{"六十六・五",
                                   {"ろく", "じゅー", "ろく", "てん", "ご"},
                                   JapaneseSemioticType::DECIMAL}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "66.5", false, false}));
  EXPECT_THAT(
      FindSpansFromSpecs("二三・〇", {{"二三・〇",
                                       {"に", "じゅー", "さん", "てん", "ぜろ"},
                                       JapaneseSemioticType::DECIMAL}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "23.0", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("〇・三四%", {{"〇・三四",
                                        {"れい", "てん", "さん", "よん"},
                                        JapaneseSemioticType::DECIMAL},
                                       {"%", {"ぱーせんと"}}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "0.34", false, true}));
  EXPECT_THAT(
      FindSpansFromSpecs("〇・〇五", {{"〇・〇五",
                                       {"れい", "てん", "れい", "ご"},
                                       JapaneseSemioticType::DECIMAL_S}}),
      ElementsAre(KanjiNumeralSpan{0, 1, "0.05", false, true}));
  EXPECT_THAT(FindSpansFromSpecs("二・〇二八",
                                 {{"二・〇二八",
                                   {"にー", "てん", "ぜろ", "にー", "はち"},
                                   JapaneseSemioticType::DECIMAL}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "2.028", false, true}));
  EXPECT_THAT(FindSpansFromSpecs("二千九百五十七・一四",
                                 {{"二千九百五十七・一四",
                                   {"にせん", "きゅーひゃく", "ご", "じゅー",
                                    "なな", "てん", "いち", "よん"},
                                   JapaneseSemioticType::DECIMAL}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "2957.14", false, false}));

  // Non-decimal split path for event names keeps separate integer spans.
  EXPECT_THAT(FindSpansFromSpecs(
                  "二・二六事件",
                  {{"二", {"に"}, JapaneseSemioticType::INTEGER},
                   {"・", {"sil-s"}},
                   {"二六", {"にー", "ろく"}, JapaneseSemioticType::DIGITS},
                   {"事件", {"じけん"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "2", false, true},
                          KanjiNumeralSpan{2, 3, "26", false, true}));

  // ASCII decimals and invalid/non-numeric decimal forms are not converted.
  EXPECT_THAT(
      FindSpansFromSpecs(
          "1.5",
          {{"1.5", {"いっ", "てん", "ご"}, JapaneseSemioticType::DECIMAL}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs("一・十五", {{"一・十五",
                                               {"いっ", "てん", "じゅー", "ご"},
                                               JapaneseSemioticType::DECIMAL}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs(
          "一・五余",
          {{"一・五", {"いっ", "てん", "ご"}, JapaneseSemioticType::DECIMAL},
           {"余", {"よ"}}}),
      IsEmpty());
}

TEST(FindKanjiNumeralSpansTest, SemioticKunyomiAndNonNumericExceptions) {
  // Kun'yomi dates and counter sandhi on semiotic INTEGER nodes stay in kana.
  EXPECT_THAT(FindSpansFromSpecs(
                  "三日", {{"三", {"みっ"}, JapaneseSemioticType::INTEGER},
                           {"日", {"か"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "十日", {{"十", {"とー"}, JapaneseSemioticType::INTEGER},
                           {"日", {"か"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "十日", {{"十", {"じゅー"}, JapaneseSemioticType::INTEGER},
                           {"日", {"か"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs(
          "二十日", {{"二十", {"に", "じゅー"}, JapaneseSemioticType::INTEGER},
                     {"日", {"か"}}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs(
          "二〇日", {{"二〇", {"に", "じゅー"}, JapaneseSemioticType::INTEGER},
                     {"日", {"か"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "一つ", {{"一", {"ひと"}, JapaneseSemioticType::INTEGER},
                           {"つ", {"つ"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "四つ", {{"四", {"よっ"}, JapaneseSemioticType::INTEGER},
                           {"つ", {"つ"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs("四つ", {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"つ", {"つ"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "七つ", {{"七", {"なな"}, JapaneseSemioticType::INTEGER},
                           {"つ", {"つ"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "一人", {{"一", {"ひと"}, JapaneseSemioticType::INTEGER},
                           {"人", {"り"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "二人", {{"二", {"ふた"}, JapaneseSemioticType::INTEGER},
                           {"人", {"り"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "一箱", {{"一", {"ひと"}, JapaneseSemioticType::INTEGER},
                           {"箱", {"はこ"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs("三部屋",
                                 {{"三", {"み"}, JapaneseSemioticType::INTEGER},
                                  {"部屋", {"へや"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs("四部屋",
                                 {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"部屋", {"へや"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs("四晩", {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"晩", {"ばん"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "百七つ",
                  {{"百七", {"ひゃく", "なな"}, JapaneseSemioticType::INTEGER},
                   {"つ", {"つ"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs(
          "百四つ", {{"百四", {"ひゃく", "よ"}, JapaneseSemioticType::INTEGER},
                     {"つ", {"つ"}}}),
      IsEmpty());

  // Placeholder circle marks (`〇`, `〇〇` read `まる`) stay in kana.
  EXPECT_THAT(
      FindSpansFromSpecs(
          "〇〇さん",
          {{"〇〇", {"まる", "まる"}, JapaneseSemioticType::DIGITS_ZERO_MARU},
           {"さん", {"さん"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "〇をつける",
                  {{"〇", {"まる"}, JapaneseSemioticType::DIGITS_ZERO_MARU},
                   {"を", {"を"}},
                   {"つける", {"つける"}}}),
              IsEmpty());

  // Approximate suffixes, iteration marks, and indefinite quantifier prefixes.
  EXPECT_THAT(FindSpansFromSpecs(
                  "千余人", {{"千", {"せん"}, JapaneseSemioticType::INTEGER},
                             {"余人", {"よにん"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "十数人", {{"十", {"じゅー"}, JapaneseSemioticType::INTEGER},
                             {"数", {"すー"}},
                             {"人", {"にん"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs("百数十人",
                         {{"百", {"ひゃく"}, JapaneseSemioticType::INTEGER},
                          {"数十人", {"すー", "じゅー", "にん"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "幾百人", {{"幾", {"いく"}},
                             {"百", {"ひゃく"}, JapaneseSemioticType::INTEGER},
                             {"人", {"にん"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "三々五々", {{"三", {"さん"}, JapaneseSemioticType::INTEGER},
                               {"々", {"さん"}},
                               {"五", {"ご"}, JapaneseSemioticType::INTEGER},
                               {"々", {"ご"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "七不思議", {{"七", {"なな"}, JapaneseSemioticType::INTEGER},
                               {"不思議", {"ふしぎ"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs("四重", {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"重", {"え"}}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs("四月", {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"月", {"つき"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "七月", {{"七", {"なな"}, JapaneseSemioticType::INTEGER},
                           {"月", {"つき"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs("四ツ谷",
                                 {{"四", {"よ"}, JapaneseSemioticType::INTEGER},
                                  {"ツ", {"つ"}},
                                  {"谷", {"たに"}}}),
              IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "七ツ屋", {{"七", {"なな"}, JapaneseSemioticType::INTEGER},
                             {"ツ", {"つ"}},
                             {"屋", {"や"}}}),
              IsEmpty());
  EXPECT_THAT(
      FindSpansFromSpecs("七転び八起き",
                         {{"七", {"なな"}, JapaneseSemioticType::INTEGER},
                          {"転び", {"ころび"}},
                          {"八", {"や"}, JapaneseSemioticType::INTEGER},
                          {"起き", {"おき"}}}),
      IsEmpty());
  EXPECT_THAT(FindSpansFromSpecs(
                  "3千", {{"3", {"さん"}, JapaneseSemioticType::INTEGER},
                          {"千", {"ぜん"}, JapaneseSemioticType::INTEGER}}),
              IsEmpty());
  // Semiotic node with empty subnodes is ignored.
  EXPECT_THAT(
      FindSpansFromSpecs("五人", {{"五", {}, JapaneseSemioticType::INTEGER},
                                  {"人", {"にん"}}}),
      IsEmpty());
}

TEST(FindKanjiNumeralSpansTest, IchibanOrdinalAndAdverb) {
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
  // Lexicalized `一番` immediately after a numeral node (semiotic or not) is
  // not converted into `1` (avoids emitting `201ばんめ`).
  EXPECT_THAT(FindSpansFromSpecs(
                  "二十一番目",
                  {{"二十", {"に", "じゅー"}, JapaneseSemioticType::INTEGER},
                   {"一番", {"いちばん"}},
                   {"目", {"め"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "20", false, false}));
}

TEST(FindKanjiNumeralSpansTest, NonSemioticFallbacksAndLexicalizedWords) {
  // Split non-semiotic place-value runs (e.g. `十二月`, `十七日`,
  // `三百五十五`).
  EXPECT_THAT(
      FindSpans("十二月", {{"十", "じゅー"}, {"二", "に"}, {"月", "がつ"}}),
      ElementsAre(KanjiNumeralSpan{0, 2, "12", false, false}));
  EXPECT_THAT(
      FindSpans("十七日", {{"十", "じゅー"}, {"七", "しち"}, {"日", "にち"}}),
      ElementsAre(KanjiNumeralSpan{0, 2, "17", false, false}));
  EXPECT_THAT(FindSpans("三百五十五", {{"三百", "さんびゃく"},
                                       {"五", "ご"},
                                       {"十", "じゅー"},
                                       {"五", "ご"}}),
              ElementsAre(KanjiNumeralSpan{0, 4, "355", false, false}));
  EXPECT_THAT(
      FindSpans("十四日", {{"十", "じゅー"}, {"四", "よっ"}, {"日", "か"}}),
      ElementsAre(KanjiNumeralSpan{0, 2, "14", false, false}));
  EXPECT_THAT(
      FindSpans("二十四日",
                {{"二", "に"}, {"十", "じゅー"}, {"四", "よっ"}, {"日", "か"}}),
      ElementsAre(KanjiNumeralSpan{0, 3, "24", false, false}));

  // Single non-semiotic Kanji digits with alternate on'yomi readings.
  EXPECT_THAT(FindSpans("七人", {{"七", "しち"}, {"人", "にん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "7", false, true}));
  EXPECT_THAT(FindSpans("九年", {{"九", "く"}, {"年", "ねん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "9", false, true}));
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
  // Whitespace splits consecutive non-semiotic single digits.
  EXPECT_THAT(FindSpans("三 五", {{"三", "さん"}, {"五", "ご"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "3", false, true},
                          KanjiNumeralSpan{1, 2, "5", false, true}));

  // Non-semiotic lexicalized words, idioms, kun'yomi, and mixed Arabic+Kanji
  // stay in kana.
  EXPECT_THAT(FindSpans("", {}), IsEmpty());
  EXPECT_THAT(
      FindSpans("3千万", {{"3", "さん"}, {"千", "ぜん"}, {"万", "まん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("幾百人", {{"幾", "いく"}, {"百", "ひゃく"}, {"人", "にん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("何百人", {{"何", "なん"}, {"百", "びゃく"}, {"人", "にん"}}),
      IsEmpty());
  EXPECT_THAT(
      FindSpans("数十人", {{"数", "すー"}, {"十", "じゅー"}, {"人", "にん"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("二十日", {{"二十", "はつ"}, {"日", "か"}}), IsEmpty());
  EXPECT_THAT(FindSpans("二十歳", {{"二十歳", "はたち"}}), IsEmpty());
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
  EXPECT_THAT(FindSpans("九九", {{"九九", "くく"}}), IsEmpty());
  EXPECT_THAT(FindSpans("七五三", {{"七五三", "しめ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("一二三", {{"一二三", "ひふみ"}}), IsEmpty());
  EXPECT_THAT(FindSpans("九十九", {{"九十九", "つくも"}}), IsEmpty());
  EXPECT_THAT(FindSpans("八百", {{"八百", "やお"}}), IsEmpty());
  EXPECT_THAT(FindSpans("百千", {{"百", "ひゃく"}, {"千", "せん"}}), IsEmpty());
  EXPECT_THAT(
      FindSpans("百八つ", {{"百", "ひゃく"}, {"八", "やっ"}, {"つ", "つ"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("四ツ谷", {{"四", "よ"}, {"ツ", "つ"}, {"谷", "たに"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("七ツ屋", {{"七", "なな"}, {"ツ", "つ"}, {"屋", "や"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("四重", {{"四", "よ"}, {"重", "え"}}), IsEmpty());
  EXPECT_THAT(FindSpans("四月", {{"四", "よ"}, {"月", "つき"}}), IsEmpty());
  EXPECT_THAT(
      FindSpans(
          "七転び八起き",
          {{"七", "なな"}, {"転び", "ころび"}, {"八", "や"}, {"起き", "おき"}}),
      IsEmpty());
  // Non-semiotic multi-subnode dictionary entries (e.g. `十七`/`二十七` from
  // `special_numbers.ltsv`, where `しち` does not match semiotic `なな`).
  EXPECT_THAT(FindSpansFromSpecs("十七歳", {{"十七",
                                             {"じゅー", "しち"},
                                             JapaneseSemioticType::NONE,
                                             {"十", "七"}},
                                            {"歳", {"さい"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "17", false, false}));
  EXPECT_THAT(FindSpansFromSpecs("二十七年", {{"二十七",
                                               {"に", "じゅー", "しち"},
                                               JapaneseSemioticType::NONE,
                                               {"二", "十", "七"}},
                                              {"年", {"ねん"}}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "27", false, false}));
  EXPECT_THAT(FindSpansFromSpecs("百十七", {{"百", {"ひゃく"}},
                                            {"十七",
                                             {"じゅー", "しち"},
                                             JapaneseSemioticType::NONE,
                                             {"十", "七"}}}),
              ElementsAre(KanjiNumeralSpan{0, 2, "117", false, false}));
  // Subnode spellings whose concatenation does not equal `surface` (e.g. `二七`
  // with `二十七` spellings) stay in kana.
  EXPECT_THAT(FindSpansFromSpecs("二七", {{"二七",
                                           {"に", "じゅー", "しち"},
                                           JapaneseSemioticType::NONE,
                                           {"二", "十", "七"}}}),
              IsEmpty());

  // Multi-node non-semiotic positional digit runs (e.g. alternate on'yomi
  // readings like `し`/`しち`/`く`, or models trained without Kanji semiotics).
  EXPECT_THAT(FindSpans("一九四五年", {{"一", "いち"},
                                       {"九", "く"},
                                       {"四", "し"},
                                       {"五", "ご"},
                                       {"年", "ねん"}}),
              ElementsAre(KanjiNumeralSpan{0, 4, "1945", false, true}));
  EXPECT_THAT(FindSpans("〇七", {{"〇", "ぜろ"}, {"七", "しち"}}),
              ElementsAre(KanjiNumeralSpan{0, 2, "07", false, true}));
  EXPECT_THAT(FindSpans("二〇二六年", {{"二", "に"},
                                       {"〇", "ぜろ"},
                                       {"二", "に"},
                                       {"六", "ろく"},
                                       {"年", "ねん"}}),
              ElementsAre(KanjiNumeralSpan{0, 4, "2026", false, true}));
  EXPECT_THAT(FindSpans("二〇二六年", {{"二", "にい"},
                                       {"〇", "ぜろ"},
                                       {"二", "にい"},
                                       {"六", "ろく"},
                                       {"年", "ねん"}}),
              ElementsAre(KanjiNumeralSpan{0, 4, "2026", false, true}));
  EXPECT_THAT(FindSpans("五人", {{"五", "ごお"}, {"人", "にん"}}),
              ElementsAre(KanjiNumeralSpan{0, 1, "5", false, true}));

  // Non-numeric positional runs and kun'yomi readings stay in kana.
  EXPECT_THAT(
      FindSpans("〇〇さん", {{"〇", "まる"}, {"〇", "まる"}, {"さん", "さん"}}),
      IsEmpty());
  EXPECT_THAT(FindSpans("一二三", {{"一", "ひ"}, {"二", "ふ"}, {"三", "み"}}),
              IsEmpty());
  EXPECT_THAT(FindSpans("五人", {{"五", "いつ"}, {"人", "にん"}}), IsEmpty());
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
