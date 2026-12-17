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

#include "tenji/kana_to_tenji.h"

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

TEST(KanaToTenjiTest, BasicKana) {
  EXPECT_THAT(KanaToTenji("あいうえお"), IsOkAndHolds("⠁⠃⠉⠋⠊"));
}

TEST(KanaToTenjiTest, BraillePassthrough) {
  EXPECT_THAT(KanaToTenji("⠓⠑⠇⠇⠕"), IsOkAndHolds("⠓⠑⠇⠇⠕"));
}

TEST(KanaToTenjiTest, Latin) {
  EXPECT_THAT(KanaToTenji("Hello"), IsOkAndHolds("⠰⠠⠓⠑⠇⠇⠕"));
  EXPECT_THAT(KanaToTenji("GOOGLE"), IsOkAndHolds("⠰⠠⠠⠛⠕⠕⠛⠇⠑"));
  EXPECT_THAT(KanaToTenji("GOOGLE ホーム"), IsOkAndHolds("⠰⠠⠠⠛⠕⠕⠛⠇⠑⠀⠮⠒⠽"));
  EXPECT_THAT(KanaToTenji("Google"), IsOkAndHolds("⠰⠠⠛⠕⠕⠛⠇⠑"));
  EXPECT_THAT(KanaToTenji("CPU"), IsOkAndHolds("⠰⠠⠠⠉⠏⠥"));
  EXPECT_THAT(KanaToTenji("LiSA"), IsOkAndHolds("⠰⠠⠇⠊⠠⠠⠎⠁"));
  EXPECT_THAT(KanaToTenji("B'z"), IsOkAndHolds("⠦⠠⠃⠄⠵⠴"));
  EXPECT_THAT(KanaToTenji("a あ"), IsOkAndHolds("⠰⠁⠀⠁"));
  EXPECT_THAT(KanaToTenji("あ a b c d"), IsOkAndHolds("⠁⠀⠦⠁⠀⠃⠀⠉⠀⠙⠴"));

  // When the output is shorter with span begin/end markers than with word
  // begin markers, the span markers are used.
  EXPECT_THAT(KanaToTenji("Hello World"), IsOkAndHolds("⠦⠠⠓⠑⠇⠇⠕⠀⠠⠺⠕⠗⠇⠙⠴"));
  EXPECT_THAT(KanaToTenji("ABC XYZ"), IsOkAndHolds("⠦⠠⠠⠁⠃⠉⠀⠠⠠⠭⠽⠵⠴"));
  EXPECT_THAT(KanaToTenji("えいご: Hi there"),
              IsOkAndHolds("⠋⠃⠐⠪⠒⠀⠦⠠⠓⠊⠀⠞⠓⠑⠗⠑⠴"));

  // We allow numbers and some punctuation internally a span.
  EXPECT_THAT(KanaToTenji("John is 1.7m tall, Mary is 1.5m tall"),
              IsOkAndHolds("⠦⠠⠚⠕⠓⠝⠀⠊⠎⠀⠼⠁⠲⠛⠍⠀⠞⠁⠇⠇⠰⠀⠠⠍⠁⠗⠽⠀⠊⠎⠀⠼⠁⠲⠑⠍⠀⠞⠁⠇⠇⠴"));
  // The ⠔ corresponds to the minus sign that is transformed upstream.
  EXPECT_THAT(KanaToTenji("Result: ⠔2 points"),
              IsOkAndHolds("⠦⠠⠗⠑⠎⠥⠇⠞⠒⠀⠔⠼⠃⠀⠏⠕⠊⠝⠞⠎⠴"));
}

// The Braille for semicolon is confusable with ゐ/ヰ.
TEST(KanaToTenjiTest, LatinSemicolon) {
  EXPECT_THAT(KanaToTenji(";"), IsOkAndHolds("⠦⠆⠴"));
  EXPECT_THAT(KanaToTenji("a;"), IsOkAndHolds("⠦⠁⠆⠴"));
  EXPECT_THAT(KanaToTenji(";a"), IsOkAndHolds("⠦⠆⠁⠴"));
  EXPECT_THAT(KanaToTenji("Yes;"), IsOkAndHolds("⠦⠠⠽⠑⠎⠆⠴"));
  EXPECT_THAT(KanaToTenji("Hello; World"), IsOkAndHolds("⠦⠠⠓⠑⠇⠇⠕⠆⠀⠠⠺⠕⠗⠇⠙⠴"));
}

TEST(KanaToTenjiTest, Numbers) {
  EXPECT_THAT(KanaToTenji("123"), IsOkAndHolds("⠼⠁⠃⠉"));
  EXPECT_THAT(KanaToTenji("6にん"), IsOkAndHolds("⠼⠋⠇⠴"));
  EXPECT_THAT(KanaToTenji("6えん"), IsOkAndHolds("⠼⠋⠤⠋⠴"));
  EXPECT_THAT(KanaToTenji("5ら"), IsOkAndHolds("⠼⠑⠤⠑"));
  EXPECT_THAT(KanaToTenji("3りゃく"), IsOkAndHolds("⠼⠉⠈⠑⠩"));
  EXPECT_THAT(KanaToTenji("3リャク"), IsOkAndHolds("⠼⠉⠈⠑⠩"));
  EXPECT_THAT(KanaToTenji("2ウィーク"), IsOkAndHolds("⠼⠃⠢⠃⠒⠩"));
  EXPECT_THAT(KanaToTenji("1うぉ"), IsOkAndHolds("⠼⠁⠢⠊"));
  EXPECT_THAT(KanaToTenji("1いぇ"), IsOkAndHolds("⠼⠁⠈⠋"));
  EXPECT_THAT(KanaToTenji("2.5"), IsOkAndHolds("⠼⠃⠂⠑"));
  EXPECT_THAT(KanaToTenji("1,234"), IsOkAndHolds("⠼⠁⠄⠃⠉⠙"));
}

TEST(KanaToTenjiTest, Superscripts) {
  EXPECT_THAT(KanaToTenji("m²"), IsOkAndHolds("⠰⠍⠣"));
  EXPECT_THAT(KanaToTenji("m³"), IsOkAndHolds("⠰⠍⠩"));
}

TEST(KanaToTenjiTest, Subscripts) {
  EXPECT_THAT(KanaToTenji("B₂"), IsOkAndHolds("⠰⠠⠃⠼⠃"));
}

TEST(KanaToTenjiTest, Units) {
  EXPECT_THAT(KanaToTenji("km/s"), IsOkAndHolds("⠰⠅⠍⠌⠎"));
  EXPECT_THAT(KanaToTenji("1cm"), IsOkAndHolds("⠼⠁⠰⠉⠍"));
  EXPECT_THAT(KanaToTenji("1kg"), IsOkAndHolds("⠼⠁⠰⠅⠛"));
  EXPECT_THAT(KanaToTenji("1MHz"), IsOkAndHolds("⠼⠁⠰⠠⠍⠠⠓⠵"));
  EXPECT_THAT(KanaToTenji("1kHz"), IsOkAndHolds("⠼⠁⠰⠅⠠⠓⠵"));
}

TEST(KanaToTenjiTest, InternalWhitespace) {
  EXPECT_THAT(KanaToTenji("あ　い"), IsOkAndHolds("⠁\u2800⠃"));
}

TEST(KanaToTenjiTest, SpaceAfterInJapaneseContext) {
  // Some symbols, such as "." (period) and "·" (U+00B7 MIDDLE DOT) only
  // require a space after them but only in Japanese contexts.

  // A period in a number context does not require a space after it.
  EXPECT_THAT(KanaToTenji("1.2"), IsOkAndHolds("⠼⠁⠂⠃"));

  // A period in a Latin context does not require a space after it.
  EXPECT_THAT(KanaToTenji("google.com"), IsOkAndHolds("⠦⠛⠕⠕⠛⠇⠑⠲⠉⠕⠍⠴"));

  // A period in a Japanese context requires 2 spaces after it.
  EXPECT_THAT(KanaToTenji("あ.って"), IsOkAndHolds("⠁⠲⠀⠀⠂⠟"));

  // "·" (U+00B7 MIDDLE DOT) in a Japanese context requires a space after.
  EXPECT_THAT(KanaToTenji("あ·が"), IsOkAndHolds("⠁⠐⠀⠐⠡"));

  // "⋅" (U+22C5 DOT OPERATOR) in a number context does not require a space
  // after it.
  EXPECT_THAT(KanaToTenji("2⋅6÷9=4/3"), IsOkAndHolds("⠼⠃⠐⠼⠋⠌⠌⠼⠊⠒⠒⠼⠙⠌⠼⠉"));

  // A question mark in a Latin context does not require a space after it.
  EXPECT_THAT(KanaToTenji("a?b"), IsOkAndHolds("⠦⠁⠢⠃⠴"));

  // A question mark in a Japanese context requires 2 spaces after it.
  EXPECT_THAT(KanaToTenji("あ?ふぁ"), IsOkAndHolds("⠁⠢⠀⠀⠢⠥"));
}

TEST(KanaToTenjiTest, Url) {
  // This should use Japanese Computer Braille (情報処理点字),
  // which a special mode surrounded by ⠠⠦<...>⠴, where some symbols
  // and capitalization notation are different from the standard Japanese
  // Braille. However, we do not support this mode yet.
  EXPECT_THAT(KanaToTenji("http://a.jp/b/c.html"),
              IsOkAndHolds("⠦⠓⠞⠞⠏⠒⠌⠌⠁⠲⠚⠏⠌⠃⠌⠉⠲⠓⠞⠍⠇⠴"));
}

TEST(KanaToTenjiTest, Email) {
  EXPECT_THAT(KanaToTenji("a@b.jp"), IsOkAndHolds("⠦⠁⠪⠃⠲⠚⠏⠴"));
}

TEST(KanaToTenjiTest, Edits) {
  const absl::string_view input = "123らく";
  const absl::string_view result = "⠼⠁⠃⠉⠤⠑⠩";
  icu::Edits edits;
  edits.addUnchanged(input.size());
  EXPECT_THAT(KanaToTenji(input, &edits), IsOkAndHolds(result));
  // Expecting the following Edits: +3 1->3 1->3 1->3 +3 3->3 3->3

  auto iter = edits.getFineIterator();

  // number start marker (+3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 0), IsOkAndHolds(0));
  EXPECT_THAT(subako_nlp::MapBack(iter, 1), IsOkAndHolds(0));
  EXPECT_THAT(subako_nlp::MapBack(iter, 2), IsOkAndHolds(0));

  // 1 (1->3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 3), IsOkAndHolds(0));
  EXPECT_THAT(subako_nlp::MapBack(iter, 4), IsOkAndHolds(1));
  EXPECT_THAT(subako_nlp::MapBack(iter, 5), IsOkAndHolds(1));

  // 2 (1->3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 6), IsOkAndHolds(1));
  EXPECT_THAT(subako_nlp::MapBack(iter, 7), IsOkAndHolds(2));
  EXPECT_THAT(subako_nlp::MapBack(iter, 8), IsOkAndHolds(2));

  // 3 (1->3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 9), IsOkAndHolds(2));
  EXPECT_THAT(subako_nlp::MapBack(iter, 10), IsOkAndHolds(3));
  EXPECT_THAT(subako_nlp::MapBack(iter, 11), IsOkAndHolds(3));

  // Hyphen (+3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 12), IsOkAndHolds(3));
  EXPECT_THAT(subako_nlp::MapBack(iter, 13), IsOkAndHolds(3));
  EXPECT_THAT(subako_nlp::MapBack(iter, 14), IsOkAndHolds(3));

  // ら (3->3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 15), IsOkAndHolds(3));
  EXPECT_THAT(subako_nlp::MapBack(iter, 16), IsOkAndHolds(6));
  EXPECT_THAT(subako_nlp::MapBack(iter, 17), IsOkAndHolds(6));

  // く (3->3)
  EXPECT_THAT(subako_nlp::MapBack(iter, 18), IsOkAndHolds(6));
  EXPECT_THAT(subako_nlp::MapBack(iter, 19), IsOkAndHolds(9));
  EXPECT_THAT(subako_nlp::MapBack(iter, 20), IsOkAndHolds(9));

  // end of string
  EXPECT_THAT(subako_nlp::MapBack(iter, result.size()),
              IsOkAndHolds(input.size()));
}

}  // namespace
}  // namespace tenji
