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

#ifndef TENJI_WEB_DEMO_TENJI_WEB_DEMO_CORE_H_
#define TENJI_WEB_DEMO_TENJI_WEB_DEMO_CORE_H_

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "lzma.h"
#include "unicode/edits.h"

namespace tenji::web_demo {

// Incremental XZ stream decoder with explicit memory and output size caps.
class StreamingXzDecompressor {
 public:
  static constexpr size_t kDefaultMaxDecompressedBytes = 256 * 1024 * 1024;
  static constexpr uint64_t kDefaultMaxDecoderMemLimitBytes = 128ULL << 20;
  static constexpr size_t kDefaultChunkOutBufferSize = 64 * 1024;

  explicit StreamingXzDecompressor(
      size_t max_decompressed_bytes = kDefaultMaxDecompressedBytes);
  ~StreamingXzDecompressor();

  StreamingXzDecompressor(const StreamingXzDecompressor&) = delete;
  StreamingXzDecompressor& operator=(const StreamingXzDecompressor&) = delete;

  // Feeds a compressed input chunk into the XZ decoder.
  absl::Status FeedChunk(absl::string_view chunk);

  // Finalizes the XZ stream and returns the decompressed buffer.
  absl::StatusOr<std::unique_ptr<std::string>> Finish();

  size_t compressed_bytes_fed() const { return compressed_bytes_fed_; }

 private:
  absl::Status InitIfNeeded();
  void CloseStream();

  size_t max_decompressed_bytes_;
  lzma_stream strm_ = LZMA_STREAM_INIT;
  bool initialized_ = false;
  bool stream_ended_ = false;
  bool finished_ = false;
  absl::Status sticky_error_;
  size_t compressed_bytes_fed_ = 0;
  std::unique_ptr<std::string> output_;
  std::vector<uint8_t> scratch_out_;
};

// Full analysis & conversion payload for Japanese -> Spaced Kana -> Tenji.
struct WebDemoJapaneseToTenjiResult {
  std::string normalized_text;
  icu::Edits normalization_edits;
  bool has_normalization_changes = false;

  std::string spaced_kana;
  icu::Edits ja_to_kana_edits;

  std::string tenji;
  icu::Edits kana_to_tenji_edits;
  icu::Edits ja_to_tenji_edits;

  std::string lattice_json;
  std::string whitespace_diagnostics;
};

// Rule-based conversion payload for Kana -> Tenji and Tenji -> Hiragana.
struct WebDemoTextConversionResult {
  std::string output;
  icu::Edits edits;
  size_t supported_prefix_bytes = 0;
};

// Stateful engine for the Tenji WebAssembly demo.
// Holds 8-byte-aligned FlatBuffer backing buffers for `mecari_tenji`,
// `ja_tenji_whitespace`, and optional `mecari_pron_aligner` models, while also
// exposing static rule-based `ConvertKanaToTenji` and `ConvertTenjiToHiragana`
// conversions that require zero external model files.
class TenjiWebDemoEngine {
 public:
  TenjiWebDemoEngine();
  ~TenjiWebDemoEngine();

  TenjiWebDemoEngine(const TenjiWebDemoEngine&) = delete;
  TenjiWebDemoEngine& operator=(const TenjiWebDemoEngine&) = delete;

  // Finalizes `decompressor` and loads `mecari_tenji` FlatBuffer bytes.
  absl::Status LoadMecariModelFromDecompressor(
      StreamingXzDecompressor& decompressor);

  // Loads `mecari_tenji` from either XZ-compressed (`.bin.xz`) or uncompressed
  // (`.bin`) FlatBuffer bytes.
  absl::Status LoadMecariModelBytes(absl::string_view bytes);

  // Finalizes `decompressor` and loads `ja_tenji_whitespace` FlatBuffer bytes.
  absl::Status LoadWhitespaceModelFromDecompressor(
      StreamingXzDecompressor& decompressor);

  // Loads `ja_tenji_whitespace` from either XZ-compressed (`.bin.xz`) or
  // uncompressed (`.bin`) FlatBuffer bytes.
  absl::Status LoadWhitespaceModelBytes(absl::string_view bytes);

  // Loads `mecari_pron_aligner` from either XZ-compressed (`.bin.xz`) or
  // uncompressed (`.bin`) FlatBuffer bytes.
  absl::Status LoadPronAlignerBytes(absl::string_view bytes);

  bool HasMecariModel() const { return mecari_model_ != nullptr; }
  bool HasWhitespaceModel() const { return whitespace_model_ != nullptr; }
  bool HasPronAligner() const { return pron_aligner_ != nullptr; }
  bool IsJapaneseToTenjiReady() const {
    return HasMecariModel() && HasWhitespaceModel();
  }

  // Normalizes `raw_input`, analyzes it with the loaded `mecari_tenji` and
  // `ja_tenji_whitespace` models, and converts it to Tenji Braille along with
  // step-by-step `icu::Edits`, Mecari lattice JSON, and MaxEnt whitespace
  // insertion diagnostics. When `fine_grained_alignment` is true and
  // `HasPronAligner()` holds, uses `PronAlignerData` for per-kanji alignment.
  absl::StatusOr<WebDemoJapaneseToTenjiResult> ConvertJapaneseToTenji(
      absl::string_view raw_input, bool fine_grained_alignment = true) const;

  // Converts spaced Kana (plus ASCII digits/Latin/punctuation) to Tenji Braille
  // using Tenji's embedded rule tables. Requires no external model files.
  static absl::StatusOr<WebDemoTextConversionResult> ConvertKanaToTenji(
      absl::string_view kana_input);

  // Converts Tenji Braille back to Hiragana using Tenji's embedded inverse rule
  // tables. Requires no external model files.
  static absl::StatusOr<WebDemoTextConversionResult> ConvertTenjiToHiragana(
      absl::string_view tenji_input);

 private:
  struct MecariModelHolder;
  struct WhitespaceModelHolder;
  struct PronAlignerHolder;

  absl::Status LoadUncompressedMecariModelBytes(absl::string_view bytes);
  absl::Status LoadUncompressedWhitespaceModelBytes(absl::string_view bytes);
  absl::Status LoadUncompressedPronAlignerBytes(absl::string_view bytes);

  std::unique_ptr<MecariModelHolder> mecari_model_;
  std::unique_ptr<WhitespaceModelHolder> whitespace_model_;
  std::unique_ptr<PronAlignerHolder> pron_aligner_;
};

}  // namespace tenji::web_demo

#endif  // TENJI_WEB_DEMO_TENJI_WEB_DEMO_CORE_H_
