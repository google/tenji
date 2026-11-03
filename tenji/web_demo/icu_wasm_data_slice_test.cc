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

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "unicode/edits.h"
#ifdef TENJI_EMBED_WASM_ICU_DATA
#include "unicode/udata.h"
#include "unicode/utypes.h"
#endif
#include "mecari/foreign_script/japanese_transliterator.h"
#include "tenji/japanese_to_tenji.h"
#include "tenji/web_demo/tenji_web_demo_core.h"
#include "tenji/web_demo/wasm_icu_init.h"

namespace tenji::web_demo {
namespace {

using ::testing::ElementsAre;
using ::testing::Key;

class IcuWasmDataEnvironment : public ::testing::Environment {
 public:
  void SetUp() override { ABSL_ASSERT_OK(EnsureIcuDataInitialized()); }
};

const ::testing::Environment* const kIcuEnv =
    ::testing::AddGlobalTestEnvironment(new IcuWasmDataEnvironment());

#ifdef TENJI_EMBED_WASM_ICU_DATA
TEST(IcuWasmDataSliceTest, DisablesFilesystemFallbackOutsideEmbeddedSlice) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  UErrorCode kept_err = U_ZERO_ERROR;
  icu::LocalUDataMemoryPointer kept_nfkc(
      udata_open(/*path=*/nullptr, "nrm", "nfkc", &kept_err));
  EXPECT_TRUE(U_SUCCESS(kept_err)) << u_errorName(kept_err);
  EXPECT_NE(kept_nfkc.getAlias(), nullptr);

  // `unames.icu` is present in full `icudt*.dat` on disk, but stripped from
  // `tenji_icu_wasm_data`. With `UDATA_NO_FILES`, opening it must fail rather
  // than falling back to runfiles on disk.
  UErrorCode stripped_err = U_ZERO_ERROR;
  icu::LocalUDataMemoryPointer stripped_unames(
      udata_open(/*path=*/nullptr, "icu", "unames", &stripped_err));
  EXPECT_TRUE(U_FAILURE(stripped_err));
  EXPECT_EQ(stripped_unames.getAlias(), nullptr);
}
#endif

TEST(IcuWasmDataSliceTest, SupportsTenjiBrailleInputNormalization) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  icu::Edits edits;
  ABSL_ASSERT_OK_AND_ASSIGN(
      const std::string normalized,
      tenji::NormalizeInput("  ３月１日 ㍿ ① ⅔ ㎡ １ー２  ", &edits));
  EXPECT_EQ(normalized, "  3月1日 株式会社 ① 2⁄3 m² 1-2  ");
  EXPECT_TRUE(static_cast<bool>(edits.hasChanges()));
}

TEST(IcuWasmDataSliceTest, SupportsForeignScriptIcuTransliterationRules) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  ABSL_ASSERT_OK_AND_ASSIGN(
      std::unique_ptr<mecari::JapaneseTransliterator> transliterator,
      mecari::JapaneseTransliterator::BuildWithoutData());

  ABSL_ASSERT_OK_AND_ASSIGN(
      (const std::vector<std::pair<std::string, uint8_t>> cyrillic),
      transliterator->Transliterate("Момо", /*diagnostics=*/nullptr));
  EXPECT_THAT(cyrillic, ElementsAre(Key("もも")));

  ABSL_ASSERT_OK_AND_ASSIGN(
      (const std::vector<std::pair<std::string, uint8_t>> accented_latin),
      transliterator->Transliterate("Ōnishi kafé", /*diagnostics=*/nullptr));
  EXPECT_THAT(accented_latin, ElementsAre(Key("おーにし"), Key("かふぇ")));
}

TEST(IcuWasmDataSliceTest, SupportsRuleBasedConversionsWithoutModels) {
  (void)kIcuEnv;
  ABSL_ASSERT_OK(EnsureIcuDataInitialized());

  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult kana_res,
      TenjiWebDemoEngine::ConvertKanaToTenji("とーきょーの 23く"));
  EXPECT_EQ(kana_res.output, "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩");

  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult inv_res,
      TenjiWebDemoEngine::ConvertTenjiToHiragana("⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩"));
  EXPECT_EQ(inv_res.output, "とーきょーの　23く");
}

}  // namespace
}  // namespace tenji::web_demo
