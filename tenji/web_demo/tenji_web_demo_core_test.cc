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

#include "tenji/web_demo/tenji_web_demo_core.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_matchers.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "gloop/util/coding/elias_fano/coding.h"
#include "gloop/util/coding/elias_fano/options.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "lzma.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_converter/pron_aligner_data.lite.fbs.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"
#include "subako_nlp/maxent/maxent_classifier_data.lite.fbs.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "tenji/whitespace/tenji_whitespace_model_data.lite.fbs.h"
#include "unicode/edits.h"
#include "unicode/utypes.h"

namespace tenji::web_demo {
namespace {

using ::absl_testing::IsOkAndHolds;
using ::absl_testing::StatusIs;
using ::testing::HasSubstr;
using ::testing::IsEmpty;
using ::testing::Not;
using ::testing::StartsWith;

std::string XzCompressForTest(absl::string_view input) {
  std::string out(lzma_stream_buffer_bound(input.size()), '\0');
  size_t out_pos = 0;
  const lzma_ret ret = lzma_easy_buffer_encode(
      /*preset=*/1, LZMA_CHECK_CRC64, /*allocator=*/nullptr,
      reinterpret_cast<const uint8_t*>(input.data()), input.size(),
      reinterpret_cast<uint8_t*>(out.data()), &out_pos, out.size());
  EXPECT_EQ(ret, LZMA_OK);
  out.resize(out_pos);
  return out;
}

std::string MakeTestPronAlignerFlatBufferBytes() {
  const std::vector<std::pair<absl::string_view, absl::string_view>> kPairs = {
      {"東", "とー"},
      {"京", "きょー"},
      {"晴", "は"},
      {"れ", "れ"},
  };
  std::vector<uint64_t> fps;
  fps.reserve(kPairs.size());
  for (const auto& [surface, pron] : kPairs) {
    fps.push_back(mecari::japanese_pron_aligner::PronAlignerData::Fingerprint(
        surface, pron));
  }
  absl::c_sort(fps);
  fps.erase(std::unique(fps.begin(), fps.end()), fps.end());

  elias_fano::Encoder2 encoder(static_cast<elias_fano::Options::Index>(
      elias_fano::Options::ZEROS | elias_fano::Options::ONES));
  for (const uint64_t fp : fps) {
    CHECK(encoder.Append(fp));
  }
  const absl::string_view encoded_fps = encoder.Finalize();

  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceVectorAlignment(encoded_fps.size(), sizeof(uint8_t), 8);
  const flatbuffers::Offset<flatbuffers::Vector<uint8_t>> fb_fps =
      fbb.CreateVector(reinterpret_cast<const uint8_t*>(encoded_fps.data()),
                       encoded_fps.size());
  const flatbuffers::Offset<flatbuffers::Vector<uint16_t>> fb_costs =
      fbb.CreateVector<uint16_t>(fps.size(), [](size_t) { return 0; });
  fbb.Finish(mecari::japanese_pron_aligner::CreatePronAlignerDataFbs(
      fbb, fb_fps, fb_costs));
  return std::string(reinterpret_cast<const char*>(fbb.GetBufferPointer()),
                     fbb.GetSize());
}

int32_t TotalSourceBytes(const icu::Edits& edits) {
  icu::Edits::Iterator it = edits.getFineIterator();
  UErrorCode err = U_ZERO_ERROR;
  int32_t total = 0;
  while (it.next(err)) {
    EXPECT_TRUE(U_SUCCESS(err));
    total += it.oldLength();
  }
  return total;
}

int32_t TotalDestBytes(const icu::Edits& edits) {
  icu::Edits::Iterator it = edits.getFineIterator();
  UErrorCode err = U_ZERO_ERROR;
  int32_t total = 0;
  while (it.next(err)) {
    EXPECT_TRUE(U_SUCCESS(err));
    total += it.newLength();
  }
  return total;
}

TEST(AlignedByteBufferTest, Preserves16ByteAlignmentAcrossGrowthAndShrink) {
  AlignedByteBuffer buf;
  EXPECT_TRUE(buf.empty());
  EXPECT_EQ(buf.data(), nullptr);

  std::string expected;
  std::string chunk(100 * 1024, '\0');
  for (size_t i = 0; i < 6; ++i) {
    std::fill(chunk.begin(), chunk.end(), static_cast<char>('a' + i));
    ASSERT_TRUE(buf.Append(reinterpret_cast<const uint8_t*>(chunk.data()),
                           chunk.size(), /*max_capacity=*/1024 * 1024));
    expected.append(chunk);
    EXPECT_EQ(
        reinterpret_cast<uintptr_t>(buf.data()) % AlignedByteBuffer::kAlignment,
        0u);
    EXPECT_EQ(buf.size(), expected.size());
  }
  EXPECT_EQ(buf.as_string_view(), expected);

  buf.ShrinkToFit();
  EXPECT_EQ(
      reinterpret_cast<uintptr_t>(buf.data()) % AlignedByteBuffer::kAlignment,
      0u);
  EXPECT_EQ(buf.size(), expected.size());
  EXPECT_EQ(buf.capacity(), expected.size());
  EXPECT_EQ(buf.as_string_view(), expected);
}

TEST(StreamingXzDecompressorTest, DecompressesMultiChunkStream) {
  std::string payload;
  for (int i = 0; i < 500; ++i) {
    payload += "東京の23区 点字変換テスト\n";
  }
  const std::string compressed = XzCompressForTest(payload);
  ASSERT_THAT(compressed, Not(IsEmpty()));

  StreamingXzDecompressor decompressor;
  for (size_t offset = 0; offset < compressed.size(); offset += 29) {
    ABSL_ASSERT_OK(decompressor.FeedChunk(
        absl::string_view(compressed).substr(offset, 29)));
  }
  ABSL_ASSERT_OK_AND_ASSIGN(AlignedByteBuffer decompressed,
                            decompressor.Finish());
  EXPECT_EQ(reinterpret_cast<uintptr_t>(decompressed.data()) %
                AlignedByteBuffer::kAlignment,
            0u);
  EXPECT_EQ(decompressed.as_string_view(), payload);
  EXPECT_EQ(decompressed.capacity(), payload.size());
  EXPECT_EQ(decompressor.compressed_bytes_fed(), compressed.size());
  EXPECT_THAT(decompressor.Finish(),
              StatusIs(absl::StatusCode::kFailedPrecondition));
}

TEST(StreamingXzDecompressorTest,
     RejectsCorruptDataTrailingBytesAndEnforcesMaxSize) {
  {
    StreamingXzDecompressor decompressor;
    EXPECT_THAT(decompressor.FeedChunk("not-an-xz-stream"),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
  {
    const std::string compressed =
        XzCompressForTest("valid payload") + "trailing";
    StreamingXzDecompressor decompressor;
    EXPECT_THAT(decompressor.FeedChunk(compressed),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
  {
    const std::string compressed = XzCompressForTest(std::string(4096, 'T'));
    StreamingXzDecompressor small_cap_decompressor(
        /*max_decompressed_bytes=*/64);
    const absl::Status feed_status =
        small_cap_decompressor.FeedChunk(compressed);
    if (feed_status.ok()) {
      EXPECT_THAT(small_cap_decompressor.Finish(),
                  StatusIs(absl::StatusCode::kResourceExhausted));
    } else {
      EXPECT_THAT(feed_status, StatusIs(absl::StatusCode::kResourceExhausted));
    }
  }
}

TEST(TenjiWebDemoEngineTest, ConvertsKanaToTenjiWithoutModels) {
  constexpr absl::string_view kKana = "とーきょーの 23く";
  ABSL_ASSERT_OK_AND_ASSIGN(const WebDemoTextConversionResult res,
                            TenjiWebDemoEngine::ConvertKanaToTenji(kKana));
  EXPECT_EQ(res.output, "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩");
  EXPECT_EQ(res.supported_prefix_bytes, kKana.size());
  EXPECT_EQ(TotalSourceBytes(res.edits), static_cast<int32_t>(kKana.size()));
  EXPECT_EQ(TotalDestBytes(res.edits), static_cast<int32_t>(res.output.size()));

  ABSL_ASSERT_OK_AND_ASSIGN(const WebDemoTextConversionResult empty_res,
                            TenjiWebDemoEngine::ConvertKanaToTenji(""));
  EXPECT_THAT(empty_res.output, IsEmpty());
  EXPECT_EQ(empty_res.supported_prefix_bytes, 0u);

  constexpr absl::string_view kWithUnsupported = "あ漢字";
  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult partial_res,
      TenjiWebDemoEngine::ConvertKanaToTenji(kWithUnsupported));
  EXPECT_EQ(partial_res.output, "⠁");
  EXPECT_EQ(partial_res.supported_prefix_bytes, 3u);

  // Full-width ideographic spaces (U+3000) copied from `Spaced kana` /
  // `TenjiToHiragana` round-trip identically to ASCII spaces, including after
  // single-word and multi-word Latin spans.
  constexpr absl::string_view kFullWidthKana = "とーきょーの　23く";
  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult fw_res,
      TenjiWebDemoEngine::ConvertKanaToTenji(kFullWidthKana));
  EXPECT_EQ(fw_res.output, "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩");
  EXPECT_EQ(fw_res.supported_prefix_bytes, kFullWidthKana.size());
  EXPECT_EQ(TotalSourceBytes(fw_res.edits),
            static_cast<int32_t>(kFullWidthKana.size()));
  EXPECT_EQ(TotalDestBytes(fw_res.edits),
            static_cast<int32_t>(fw_res.output.size()));

  constexpr absl::string_view kLatinFullWidth = "GOOGLE　ホーム";
  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult latin_fw_res,
      TenjiWebDemoEngine::ConvertKanaToTenji(kLatinFullWidth));
  EXPECT_EQ(latin_fw_res.output, "⠰⠠⠠⠛⠕⠕⠛⠇⠑⠀⠮⠒⠽");
  EXPECT_EQ(latin_fw_res.supported_prefix_bytes, kLatinFullWidth.size());

  constexpr absl::string_view kMultiLatinFullWidth = "Hello　World";
  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult multi_latin_fw_res,
      TenjiWebDemoEngine::ConvertKanaToTenji(kMultiLatinFullWidth));
  EXPECT_EQ(multi_latin_fw_res.output, "⠦⠠⠓⠑⠇⠇⠕⠀⠠⠺⠕⠗⠇⠙⠴");

  constexpr absl::string_view kPartialFullWidth = "あ　漢字";
  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult partial_fw_res,
      TenjiWebDemoEngine::ConvertKanaToTenji(kPartialFullWidth));
  EXPECT_EQ(partial_fw_res.output, "⠁⠀");
  EXPECT_EQ(partial_fw_res.supported_prefix_bytes, 6u);
}

TEST(TenjiWebDemoEngineTest, ConvertsTenjiToHiraganaWithoutModels) {
  constexpr absl::string_view kTenji = "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩";
  ABSL_ASSERT_OK_AND_ASSIGN(const WebDemoTextConversionResult res,
                            TenjiWebDemoEngine::ConvertTenjiToHiragana(kTenji));
  EXPECT_EQ(res.output, "とーきょーの　23く");
  EXPECT_EQ(TotalSourceBytes(res.edits), static_cast<int32_t>(kTenji.size()));
  EXPECT_EQ(TotalDestBytes(res.edits), static_cast<int32_t>(res.output.size()));

  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult latin_span_res,
      TenjiWebDemoEngine::ConvertTenjiToHiragana("⠦⠠⠛⠕⠕⠛⠇⠑⠀⠠⠚⠁⠏⠁⠝⠴"));
  EXPECT_EQ(latin_span_res.output, "Google Japan");

  ABSL_ASSERT_OK_AND_ASSIGN(
      const WebDemoTextConversionResult latin_words_res,
      TenjiWebDemoEngine::ConvertTenjiToHiragana("⠰⠛⠕⠕⠛⠇⠑⠀⠰⠚⠁⠏⠁⠝"));
  EXPECT_EQ(latin_words_res.output, "google japan");

  ABSL_ASSERT_OK_AND_ASSIGN(const WebDemoTextConversionResult empty_res,
                            TenjiWebDemoEngine::ConvertTenjiToHiragana(""));
  EXPECT_THAT(empty_res.output, IsEmpty());
}

TEST(TenjiWebDemoEngineTest, RejectsMissingOrInvalidModelBuffers) {
  TenjiWebDemoEngine engine;
  EXPECT_FALSE(engine.HasMecariModel());
  EXPECT_FALSE(engine.HasWhitespaceModel());
  EXPECT_FALSE(engine.HasPronAligner());
  EXPECT_FALSE(engine.IsJapaneseToTenjiReady());
  EXPECT_THAT(engine.ConvertJapaneseToTenji("東京"),
              StatusIs(absl::StatusCode::kFailedPrecondition));

  EXPECT_THAT(engine.LoadMecariModelBytes(""),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadMecariModelBytes("short"),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadMecariModelBytes("0000BAD!00000000"),
              StatusIs(absl::StatusCode::kInvalidArgument));

  EXPECT_THAT(engine.LoadWhitespaceModelBytes(""),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadWhitespaceModelBytes("short"),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadWhitespaceModelBytes("0000BAD!00000000"),
              StatusIs(absl::StatusCode::kInvalidArgument));

  EXPECT_THAT(engine.LoadPronAlignerBytes(""),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadPronAlignerBytes("corrupt-pron-aligner"),
              StatusIs(absl::StatusCode::kInvalidArgument));

  // Incomplete Mecari FlatBuffer with valid MJL0 identifier but missing nested
  // tables must be rejected cleanly without dereferencing null pointers.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto root =
        mecari::CreateJapaneseAnalyzerWithLinearNodeScorerData(fbb);
    mecari::FinishJapaneseAnalyzerWithLinearNodeScorerDataBuffer(fbb, root);
    const std::string bytes(
        reinterpret_cast<const char*>(fbb.GetBufferPointer()), fbb.GetSize());
    EXPECT_THAT(engine.LoadMecariModelBytes(bytes),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }

  // Incomplete TenjiWhitespaceModelDataFb with valid TJW0 identifier but
  // missing/incomplete nested MaxEntClassifierData must be rejected cleanly.
  {
    flatbuffers::FlatBufferBuilder fbb;
    const auto root = CreateTenjiWhitespaceModelDataFb(fbb, /*version=*/1);
    FinishTenjiWhitespaceModelDataFbBuffer(fbb, root);
    const std::string bytes(
        reinterpret_cast<const char*>(fbb.GetBufferPointer()), fbb.GetSize());
    EXPECT_THAT(engine.LoadWhitespaceModelBytes(bytes),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
  {
    flatbuffers::FlatBufferBuilder nested_fbb;
    const auto nested_root = subako_nlp::CreateMaxEntClassifierData(nested_fbb);
    subako_nlp::FinishMaxEntClassifierDataBuffer(nested_fbb, nested_root);
    flatbuffers::FlatBufferBuilder outer_fbb;
    const auto nested_vec = outer_fbb.CreateVector(
        nested_fbb.GetBufferPointer(), nested_fbb.GetSize());
    const auto outer_root =
        CreateTenjiWhitespaceModelDataFb(outer_fbb, /*version=*/1, nested_vec);
    FinishTenjiWhitespaceModelDataFbBuffer(outer_fbb, outer_root);
    const std::string bytes(
        reinterpret_cast<const char*>(outer_fbb.GetBufferPointer()),
        outer_fbb.GetSize());
    EXPECT_THAT(engine.LoadWhitespaceModelBytes(bytes),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(AlignedByteBufferTest, AppendEdgeCasesMoveAndShrinkToFit) {
  AlignedByteBuffer buf;
  EXPECT_TRUE(buf.Append(nullptr, 0, /*max_capacity=*/0));
  EXPECT_FALSE(buf.Append(nullptr, 4, /*max_capacity=*/64));
  EXPECT_TRUE(buf.Reserve(32));
  EXPECT_GE(buf.capacity(), 32u);
  buf.ShrinkToFit();
  EXPECT_EQ(buf.capacity(), 0u);
  EXPECT_EQ(buf.data(), nullptr);

  const std::string chunk(100, 'x');
  EXPECT_TRUE(buf.Append(reinterpret_cast<const uint8_t*>(chunk.data()),
                         chunk.size(), /*max_capacity=*/128));
  EXPECT_EQ(
      reinterpret_cast<uintptr_t>(buf.data()) % AlignedByteBuffer::kAlignment,
      0u);
  EXPECT_EQ(buf.as_string_view(), chunk);

  // max_capacity smaller than current size_ must fail without underflow or
  // modifying the buffer.
  EXPECT_FALSE(buf.Append(reinterpret_cast<const uint8_t*>("y"), 1,
                          /*max_capacity=*/16));
  EXPECT_EQ(buf.as_string_view(), chunk);
  // Hitting max_capacity cleanly rejects excess bytes.
  EXPECT_FALSE(buf.Append(reinterpret_cast<const uint8_t*>(chunk.data()), 29,
                          /*max_capacity=*/128));
  EXPECT_EQ(buf.as_string_view(), chunk);

  AlignedByteBuffer moved_ctor(std::move(buf));
  EXPECT_EQ(moved_ctor.as_string_view(), chunk);
  AlignedByteBuffer moved_assign;
  moved_assign = std::move(moved_ctor);
  EXPECT_EQ(moved_assign.as_string_view(), chunk);
  moved_assign.Reset();
  EXPECT_TRUE(moved_assign.empty());

  ABSL_ASSERT_OK_AND_ASSIGN(AlignedByteBuffer empty_copy,
                            AlignedByteBuffer::CopyFrom(""));
  EXPECT_TRUE(empty_copy.empty());
}

TEST(StreamingXzDecompressorTest, HandlesEmptyChunkAfterEndAndRejectsTrailing) {
  const std::string payload = "単一チャンクXZテスト";
  const std::string compressed = XzCompressForTest(payload);
  ASSERT_THAT(compressed, Not(IsEmpty()));

  {
    StreamingXzDecompressor decompressor;
    ABSL_ASSERT_OK(decompressor.FeedChunk(compressed));
    ABSL_ASSERT_OK(decompressor.FeedChunk(""));
    ABSL_ASSERT_OK_AND_ASSIGN(AlignedByteBuffer decompressed,
                              decompressor.Finish());
    EXPECT_EQ(decompressed.as_string_view(), payload);
  }
  {
    StreamingXzDecompressor decompressor;
    ABSL_ASSERT_OK(decompressor.FeedChunk(compressed));
    EXPECT_THAT(decompressor.FeedChunk("trailing"),
                StatusIs(absl::StatusCode::kInvalidArgument));
  }
}

TEST(TenjiWebDemoEngineTest, LoadsRawAndXzPronAlignerBuffers) {
  TenjiWebDemoEngine engine;
  const std::string raw_aligner = MakeTestPronAlignerFlatBufferBytes();
  ABSL_ASSERT_OK(engine.LoadPronAlignerBytes(raw_aligner));
  EXPECT_TRUE(engine.HasPronAligner());

  const std::string xz_aligner = XzCompressForTest(raw_aligner);
  ABSL_ASSERT_OK(engine.LoadPronAlignerBytes(xz_aligner));
  EXPECT_TRUE(engine.HasPronAligner());

  ABSL_ASSERT_OK_AND_ASSIGN(AlignedByteBuffer aligner_buf,
                            AlignedByteBuffer::CopyFrom(raw_aligner));
  ABSL_ASSERT_OK(engine.LoadPronAlignerFromBuffer(aligner_buf));
  EXPECT_TRUE(aligner_buf.empty());
  EXPECT_TRUE(engine.HasPronAligner());

  AlignedByteBuffer empty_buf;
  EXPECT_THAT(engine.LoadMecariModelFromBuffer(empty_buf),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadWhitespaceModelFromBuffer(empty_buf),
              StatusIs(absl::StatusCode::kInvalidArgument));
  EXPECT_THAT(engine.LoadPronAlignerFromBuffer(empty_buf),
              StatusIs(absl::StatusCode::kInvalidArgument));

  ABSL_ASSERT_OK_AND_ASSIGN(
      AlignedByteBuffer bad_mecari,
      AlignedByteBuffer::CopyFrom("0000BAD!00000000invalid"));
  EXPECT_THAT(engine.LoadMecariModelFromBuffer(bad_mecari),
              StatusIs(absl::StatusCode::kInvalidArgument));
  ABSL_ASSERT_OK_AND_ASSIGN(
      AlignedByteBuffer bad_ws,
      AlignedByteBuffer::CopyFrom("0000BAD!00000000invalid"));
  EXPECT_THAT(engine.LoadWhitespaceModelFromBuffer(bad_ws),
              StatusIs(absl::StatusCode::kInvalidArgument));
}

}  // namespace
}  // namespace tenji::web_demo
