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

#include "tenji/tenji_to_kana.h"

#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "unicode/edits.h"

namespace tenji {
namespace {

using ::absl_testing::IsOkAndHolds;

TEST(TenjiToKanaTest, BasicTenji) {
  EXPECT_THAT(TenjiToHiragana("⠁⠃⠉⠋⠊"), IsOkAndHolds("あいうえお"));
  EXPECT_THAT(TenjiToHiragana("⠁⠴⠐⠻⠴"), IsOkAndHolds("あんぜん"));
  EXPECT_THAT(TenjiToHiragana("⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩"),
              IsOkAndHolds("とーきょーの　23く"));
}

TEST(TenjiToKanaTest, Numbers) {
  EXPECT_THAT(TenjiToHiragana("⠼⠁⠃⠉"), IsOkAndHolds("123"));
  EXPECT_THAT(TenjiToHiragana("⠼⠁⠂⠃"), IsOkAndHolds("1.2"));
  EXPECT_THAT(TenjiToHiragana("⠼⠉⠤⠼⠃⠁⠤⠼⠉"), IsOkAndHolds("3-21-3"));
  // Space ends number context and produces a full-width space.
  EXPECT_THAT(TenjiToHiragana("⠼⠁⠃⠀⠁"), IsOkAndHolds("12\u3000あ"));
}

TEST(TenjiToKanaTest, Latin) {
  EXPECT_THAT(TenjiToHiragana("⠰⠁⠃⠉"), IsOkAndHolds("abc"));
  EXPECT_THAT(TenjiToHiragana("⠰⠠⠁⠃⠉"), IsOkAndHolds("Abc"));
  EXPECT_THAT(TenjiToHiragana("⠰⠠⠠⠁⠃⠉"), IsOkAndHolds("ABC"));
  EXPECT_THAT(TenjiToHiragana("⠦⠁⠃⠉⠴"), IsOkAndHolds("abc"));
}

TEST(TenjiToKanaTest, LatinWordWithSpace) {
  // Space within a kLatinWord context → half-width space (from latin trie),
  // ends Latin context. After the space, context reverts to Japanese,
  // so ⠉⠙ = うる.
  // ⠰⠁⠃⠀⠉⠙ = LatinWordStart + a + b + BrailleSpace + う + る
  EXPECT_THAT(TenjiToHiragana("⠰⠁⠃⠀⠉⠙"), IsOkAndHolds("ab うる"));
}

TEST(TenjiToKanaTest, LatinSpanWithSpace) {
  // Space within a kLatinSpan context → half-width space.
  // ⠦⠁⠃⠀⠉⠙⠴ = LatinSpanStart + a + b + BrailleSpace + c + d + LatinSpanEnd
  EXPECT_THAT(TenjiToHiragana("⠦⠁⠃⠀⠉⠙⠴"), IsOkAndHolds("ab cd"));
}

TEST(TenjiToKanaTest, JapaneseContextSpace) {
  // Space in Japanese context → full-width space.
  EXPECT_THAT(TenjiToHiragana("⠁⠀⠃"), IsOkAndHolds("あ\u3000い"));
}

TEST(TenjiToKanaTest, Combined) {
  EXPECT_THAT(TenjiToHiragana("⠁⠼⠁⠃⠰⠁"), IsOkAndHolds("あ12a"));
}

TEST(TenjiToKanaTest, Punctuation) {
  // ⠲ in Japanese context → 。 (Japanese full stop, preferred over '.')
  EXPECT_THAT(TenjiToHiragana("⠁⠲"), IsOkAndHolds("あ。"));
  // ⠲ in Latin context → '.' (half-width period)
  EXPECT_THAT(TenjiToHiragana("⠦⠁⠲⠴"), IsOkAndHolds("a."));
}

TEST(TenjiToKanaTest, JapaneseFullStopVsHalfWidthPeriod) {
  // ⠲⠀⠀ → 。 (Japanese full stop, consumed as a single trie key)
  EXPECT_THAT(TenjiToHiragana("⠲⠀⠀"), IsOkAndHolds("。"));
  // ⠲ alone (no trailing spaces) → 。 in Japanese context
  EXPECT_THAT(TenjiToHiragana("⠲"), IsOkAndHolds("。"));
  // ⠲ in Latin span → '.' (half-width period)
  EXPECT_THAT(TenjiToHiragana("⠦⠲⠴"), IsOkAndHolds("."));
}

TEST(TenjiToKanaTest, Newlines) {
  // Newlines are passed through unchanged.
  EXPECT_THAT(TenjiToHiragana("⠁\n⠃"), IsOkAndHolds("あ\nい"));
  EXPECT_THAT(TenjiToHiragana("⠁\r\n⠃"), IsOkAndHolds("あ\r\nい"));
  // Newline resets context: number context before \n, Japanese after.
  EXPECT_THAT(TenjiToHiragana("⠼⠁\n⠁"), IsOkAndHolds("1\nあ"));
  // Newline resets context: Latin context before \n, Japanese after.
  EXPECT_THAT(TenjiToHiragana("⠰⠁\n⠁"), IsOkAndHolds("a\nあ"));
}

TEST(TenjiToKanaTest, NonBraillePassthrough) {
  // Non-Braille ASCII is passed through unchanged.
  EXPECT_THAT(TenjiToHiragana("hello"), IsOkAndHolds("hello"));
  // Non-Braille Unicode is passed through unchanged.
  EXPECT_THAT(TenjiToHiragana("東京"), IsOkAndHolds("東京"));
  // Mixed Braille and non-Braille.
  EXPECT_THAT(TenjiToHiragana("⠁hello⠃"), IsOkAndHolds("あhelloい"));
  EXPECT_THAT(TenjiToHiragana("⠁東京⠃"), IsOkAndHolds("あ東京い"));
}

TEST(TenjiToKanaTest, Edits) {
  const absl::string_view input = "⠁⠼⠁⠃";
  const absl::string_view expected = "あ12";
  icu::Edits edits;
  EXPECT_THAT(TenjiToHiragana(input, &edits), IsOkAndHolds(expected));

  auto iter = edits.getFineIterator();

  // ⠁ (3 bytes) -> あ (3 bytes): 0-3 -> 0-3
  EXPECT_THAT(subako_nlp::MapForward(iter, 0), IsOkAndHolds(0));
  EXPECT_THAT(subako_nlp::MapForward(iter, 3), IsOkAndHolds(3));

  // ⠼ (3 bytes) -> deleted: 3-6 -> (deleted)
  // ⠁ (3 bytes) -> 1 (1 byte): 6-9 -> 3-4
  EXPECT_THAT(subako_nlp::MapForward(iter, 6), IsOkAndHolds(3));
  EXPECT_THAT(subako_nlp::MapForward(iter, 9), IsOkAndHolds(4));

  // ⠃ (3 bytes) -> 2 (1 byte): 9-12 -> 4-5
  EXPECT_THAT(subako_nlp::MapForward(iter, 12), IsOkAndHolds(5));

  EXPECT_THAT(subako_nlp::MapBack(iter, 0), IsOkAndHolds(0));
  EXPECT_THAT(subako_nlp::MapBack(iter, 3), IsOkAndHolds(6));
  EXPECT_THAT(subako_nlp::MapBack(iter, 4), IsOkAndHolds(9));
  EXPECT_THAT(subako_nlp::MapBack(iter, 5), IsOkAndHolds(12));
}

// NOLINTNEXTLINE(google-readability-function-size)
TEST(TenjiToKanaTest, IndividualHiragana) {
  EXPECT_THAT(TenjiToHiragana("⠁"), IsOkAndHolds("あ"));
  EXPECT_THAT(TenjiToHiragana("⠃"), IsOkAndHolds("い"));
  EXPECT_THAT(TenjiToHiragana("⠈⠋"), IsOkAndHolds("いぇ"));
  EXPECT_THAT(TenjiToHiragana("⠉"), IsOkAndHolds("う"));
  EXPECT_THAT(TenjiToHiragana("⠐⠖"), IsOkAndHolds("うぁ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠃"), IsOkAndHolds("うぃ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠋"), IsOkAndHolds("うぇ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠊"), IsOkAndHolds("うぉ"));
  EXPECT_THAT(TenjiToHiragana("⠋"), IsOkAndHolds("え"));
  EXPECT_THAT(TenjiToHiragana("⠊"), IsOkAndHolds("お"));
  EXPECT_THAT(TenjiToHiragana("⠐⠡"), IsOkAndHolds("が"));
  EXPECT_THAT(TenjiToHiragana("⠡"), IsOkAndHolds("か"));
  EXPECT_THAT(TenjiToHiragana("⠐⠣"), IsOkAndHolds("ぎ"));
  EXPECT_THAT(TenjiToHiragana("⠣"), IsOkAndHolds("き"));
  EXPECT_THAT(TenjiToHiragana("⠈⠫"), IsOkAndHolds("きぇ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠡"), IsOkAndHolds("きゃ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠡"), IsOkAndHolds("ぎゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠩"), IsOkAndHolds("きゅ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠩"), IsOkAndHolds("ぎゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠪"), IsOkAndHolds("きょ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠪"), IsOkAndHolds("ぎょ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠩"), IsOkAndHolds("ぐ"));
  EXPECT_THAT(TenjiToHiragana("⠩"), IsOkAndHolds("く"));
  EXPECT_THAT(TenjiToHiragana("⠢⠡"), IsOkAndHolds("くぁ"));
  EXPECT_THAT(TenjiToHiragana("⠲⠡"), IsOkAndHolds("ぐぁ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠣"), IsOkAndHolds("くぃ"));
  EXPECT_THAT(TenjiToHiragana("⠲⠣"), IsOkAndHolds("ぐぃ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠫"), IsOkAndHolds("くぇ"));
  EXPECT_THAT(TenjiToHiragana("⠲⠫"), IsOkAndHolds("ぐぇ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠪"), IsOkAndHolds("くぉ"));
  EXPECT_THAT(TenjiToHiragana("⠲⠪"), IsOkAndHolds("ぐぉ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠫"), IsOkAndHolds("げ"));
  EXPECT_THAT(TenjiToHiragana("⠫"), IsOkAndHolds("け"));
  EXPECT_THAT(TenjiToHiragana("⠐⠪"), IsOkAndHolds("ご"));
  EXPECT_THAT(TenjiToHiragana("⠪"), IsOkAndHolds("こ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠱"), IsOkAndHolds("ざ"));
  EXPECT_THAT(TenjiToHiragana("⠱"), IsOkAndHolds("さ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠳"), IsOkAndHolds("じ"));
  EXPECT_THAT(TenjiToHiragana("⠳"), IsOkAndHolds("し"));
  EXPECT_THAT(TenjiToHiragana("⠈⠻"), IsOkAndHolds("しぇ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠻"), IsOkAndHolds("じぇ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠱"), IsOkAndHolds("しゃ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠱"), IsOkAndHolds("じゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠹"), IsOkAndHolds("しゅ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠹"), IsOkAndHolds("じゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠺"), IsOkAndHolds("しょ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠺"), IsOkAndHolds("じょ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠹"), IsOkAndHolds("ず"));
  EXPECT_THAT(TenjiToHiragana("⠹"), IsOkAndHolds("す"));
  EXPECT_THAT(TenjiToHiragana("⠈⠳"), IsOkAndHolds("すぃ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠻"), IsOkAndHolds("ぜ"));
  EXPECT_THAT(TenjiToHiragana("⠻"), IsOkAndHolds("せ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠺"), IsOkAndHolds("ぞ"));
  EXPECT_THAT(TenjiToHiragana("⠺"), IsOkAndHolds("そ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠕"), IsOkAndHolds("だ"));
  EXPECT_THAT(TenjiToHiragana("⠕"), IsOkAndHolds("た"));
  EXPECT_THAT(TenjiToHiragana("⠐⠗"), IsOkAndHolds("ぢ"));
  EXPECT_THAT(TenjiToHiragana("⠗"), IsOkAndHolds("ち"));
  EXPECT_THAT(TenjiToHiragana("⠈⠟"), IsOkAndHolds("ちぇ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠟"), IsOkAndHolds("ぢぇ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠕"), IsOkAndHolds("ちゃ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠕"), IsOkAndHolds("ぢゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠝"), IsOkAndHolds("ちゅ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠝"), IsOkAndHolds("ぢゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠞"), IsOkAndHolds("ちょ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠞"), IsOkAndHolds("ぢょ"));
  EXPECT_THAT(TenjiToHiragana("⠂"), IsOkAndHolds("っ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠝"), IsOkAndHolds("づ"));
  EXPECT_THAT(TenjiToHiragana("⠝"), IsOkAndHolds("つ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠕"), IsOkAndHolds("つぁ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠗"), IsOkAndHolds("つぃ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠟"), IsOkAndHolds("つぇ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠞"), IsOkAndHolds("つぉ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠟"), IsOkAndHolds("で"));
  EXPECT_THAT(TenjiToHiragana("⠟"), IsOkAndHolds("て"));
  EXPECT_THAT(TenjiToHiragana("⠈⠗"), IsOkAndHolds("てぃ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠗"), IsOkAndHolds("でぃ"));
  EXPECT_THAT(TenjiToHiragana("⠨⠝"), IsOkAndHolds("てゅ"));
  EXPECT_THAT(TenjiToHiragana("⠸⠝"), IsOkAndHolds("でゅ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠞"), IsOkAndHolds("ど"));
  EXPECT_THAT(TenjiToHiragana("⠞"), IsOkAndHolds("と"));
  EXPECT_THAT(TenjiToHiragana("⠢⠝"), IsOkAndHolds("とぅ"));
  EXPECT_THAT(TenjiToHiragana("⠲⠝"), IsOkAndHolds("どぅ"));
  EXPECT_THAT(TenjiToHiragana("⠅"), IsOkAndHolds("な"));
  EXPECT_THAT(TenjiToHiragana("⠇"), IsOkAndHolds("に"));
  EXPECT_THAT(TenjiToHiragana("⠈⠏"), IsOkAndHolds("にぇ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠅"), IsOkAndHolds("にゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠍"), IsOkAndHolds("にゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠎"), IsOkAndHolds("にょ"));
  EXPECT_THAT(TenjiToHiragana("⠍"), IsOkAndHolds("ぬ"));
  EXPECT_THAT(TenjiToHiragana("⠏"), IsOkAndHolds("ね"));
  EXPECT_THAT(TenjiToHiragana("⠎"), IsOkAndHolds("の"));
  EXPECT_THAT(TenjiToHiragana("⠐⠥"), IsOkAndHolds("ば"));
  EXPECT_THAT(TenjiToHiragana("⠠⠥"), IsOkAndHolds("ぱ"));
  EXPECT_THAT(TenjiToHiragana("⠥"), IsOkAndHolds("は"));
  EXPECT_THAT(TenjiToHiragana("⠐⠧"), IsOkAndHolds("び"));
  EXPECT_THAT(TenjiToHiragana("⠠⠧"), IsOkAndHolds("ぴ"));
  EXPECT_THAT(TenjiToHiragana("⠧"), IsOkAndHolds("ひ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠥"), IsOkAndHolds("ひゃ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠥"), IsOkAndHolds("びゃ"));
  EXPECT_THAT(TenjiToHiragana("⠨⠥"), IsOkAndHolds("ぴゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠭"), IsOkAndHolds("ひゅ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠭"), IsOkAndHolds("びゅ"));
  EXPECT_THAT(TenjiToHiragana("⠨⠭"), IsOkAndHolds("ぴゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠮"), IsOkAndHolds("ひょ"));
  EXPECT_THAT(TenjiToHiragana("⠘⠮"), IsOkAndHolds("びょ"));
  EXPECT_THAT(TenjiToHiragana("⠨⠮"), IsOkAndHolds("ぴょ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠭"), IsOkAndHolds("ぶ"));
  EXPECT_THAT(TenjiToHiragana("⠠⠭"), IsOkAndHolds("ぷ"));
  EXPECT_THAT(TenjiToHiragana("⠭"), IsOkAndHolds("ふ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠥"), IsOkAndHolds("ふぁ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠧"), IsOkAndHolds("ふぃ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠯"), IsOkAndHolds("ふぇ"));
  EXPECT_THAT(TenjiToHiragana("⠢⠮"), IsOkAndHolds("ふぉ"));
  EXPECT_THAT(TenjiToHiragana("⠨⠬"), IsOkAndHolds("ふゅ"));
  EXPECT_THAT(TenjiToHiragana("⠨⠜"), IsOkAndHolds("ふょ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠯"), IsOkAndHolds("べ"));
  EXPECT_THAT(TenjiToHiragana("⠠⠯"), IsOkAndHolds("ぺ"));
  EXPECT_THAT(TenjiToHiragana("⠯"), IsOkAndHolds("へ"));
  EXPECT_THAT(TenjiToHiragana("⠐⠮"), IsOkAndHolds("ぼ"));
  EXPECT_THAT(TenjiToHiragana("⠠⠮"), IsOkAndHolds("ぽ"));
  EXPECT_THAT(TenjiToHiragana("⠮"), IsOkAndHolds("ほ"));
  EXPECT_THAT(TenjiToHiragana("⠵"), IsOkAndHolds("ま"));
  EXPECT_THAT(TenjiToHiragana("⠷"), IsOkAndHolds("み"));
  EXPECT_THAT(TenjiToHiragana("⠈⠵"), IsOkAndHolds("みゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠽"), IsOkAndHolds("みゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠾"), IsOkAndHolds("みょ"));
  EXPECT_THAT(TenjiToHiragana("⠽"), IsOkAndHolds("む"));
  EXPECT_THAT(TenjiToHiragana("⠿"), IsOkAndHolds("め"));
  EXPECT_THAT(TenjiToHiragana("⠾"), IsOkAndHolds("も"));
  EXPECT_THAT(TenjiToHiragana("⠌"), IsOkAndHolds("や"));
  EXPECT_THAT(TenjiToHiragana("⠬"), IsOkAndHolds("ゆ"));
  EXPECT_THAT(TenjiToHiragana("⠜"), IsOkAndHolds("よ"));
  EXPECT_THAT(TenjiToHiragana("⠑"), IsOkAndHolds("ら"));
  EXPECT_THAT(TenjiToHiragana("⠓"), IsOkAndHolds("り"));
  EXPECT_THAT(TenjiToHiragana("⠈⠑"), IsOkAndHolds("りゃ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠙"), IsOkAndHolds("りゅ"));
  EXPECT_THAT(TenjiToHiragana("⠈⠚"), IsOkAndHolds("りょ"));
  EXPECT_THAT(TenjiToHiragana("⠙"), IsOkAndHolds("る"));
  EXPECT_THAT(TenjiToHiragana("⠛"), IsOkAndHolds("れ"));
  EXPECT_THAT(TenjiToHiragana("⠚"), IsOkAndHolds("ろ"));
  EXPECT_THAT(TenjiToHiragana("⠄"), IsOkAndHolds("わ"));
  EXPECT_THAT(TenjiToHiragana("⠆"), IsOkAndHolds("ゐ"));
  EXPECT_THAT(TenjiToHiragana("⠖"), IsOkAndHolds("ゑ"));
  EXPECT_THAT(TenjiToHiragana("⠔"), IsOkAndHolds("を"));
  EXPECT_THAT(TenjiToHiragana("⠴"), IsOkAndHolds("ん"));
}

}  // namespace
}  // namespace tenji
