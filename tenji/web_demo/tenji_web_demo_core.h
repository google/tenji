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
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "lzma.h"
#include "unicode/edits.h"

namespace tenji::web_demo {

// Owns a 16-byte aligned byte buffer backed by malloc/realloc so FlatBuffers
// fields marked with `(force_align: 8)` or `(force_align: 16)` (such as
// `PronAlignerDataFbs.fingerprints`, `MaxEntClassifierData.keys_index`, and
// `FeatureLookupCache.entries`) remain properly aligned on both 64-bit native
// and 32-bit WebAssembly targets without requiring a second full copy after
// streaming decompression.
class AlignedByteBuffer {
 public:
  static constexpr size_t kAlignment = 16;

  AlignedByteBuffer() = default;
  ~AlignedByteBuffer();

  AlignedByteBuffer(const AlignedByteBuffer&) = delete;
  AlignedByteBuffer& operator=(const AlignedByteBuffer&) = delete;

  AlignedByteBuffer(AlignedByteBuffer&& other) noexcept
      : raw_(std::exchange(other.raw_, nullptr)),
        offset_(std::exchange(other.offset_, 0)),
        size_(std::exchange(other.size_, 0)),
        capacity_(std::exchange(other.capacity_, 0)) {}

  AlignedByteBuffer& operator=(AlignedByteBuffer&& other) noexcept;

  static absl::StatusOr<AlignedByteBuffer> CopyFrom(absl::string_view bytes);

  bool Reserve(size_t min_capacity);
  bool Append(const uint8_t* bytes, size_t len, size_t max_capacity);
  void ShrinkToFit();
  void Reset();

  const uint8_t* data() const {
    return raw_ != nullptr ? raw_ + offset_ : nullptr;
  }
  size_t size() const { return size_; }
  size_t capacity() const { return capacity_; }
  bool empty() const { return size_ == 0; }
  absl::string_view as_string_view() const {
    return absl::string_view(reinterpret_cast<const char*>(data()), size_);
  }

 private:
  bool ReallocTo(size_t new_capacity);

  uint8_t* raw_ = nullptr;
  size_t offset_ = 0;
  size_t size_ = 0;
  size_t capacity_ = 0;
};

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

  // Finalizes the XZ stream and returns the 16-byte-aligned decompressed
  // buffer.
  absl::StatusOr<AlignedByteBuffer> Finish();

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
  AlignedByteBuffer output_;
  std::vector<uint8_t> scratch_out_;
};

// Full analysis & conversion payload for Japanese -> Spaced Kana -> Tenji.
struct WebDemoJapaneseToTenjiResult {
  std::string source_text;
  std::string normalized_text;
  icu::Edits normalization_edits;
  bool has_normalization_changes = false;

  std::string spaced_kana;
  icu::Edits ja_to_kana_edits;

  std::string tenji;
  icu::Edits kana_to_tenji_edits;
  icu::Edits ja_to_tenji_edits;

  std::string sentence_text;
  std::string mcorpus;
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
// Holds 16-byte-aligned FlatBuffer backing buffers for `mecari_tenji`,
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

  // Moves uncompressed `mecari_tenji.bin` FlatBuffer bytes from `buffer`
  // directly into the engine without copying.
  absl::Status LoadMecariModelFromBuffer(AlignedByteBuffer& buffer);

  // Loads `mecari_tenji` from either XZ-compressed (`.bin.xz`) or uncompressed
  // (`.bin`) FlatBuffer bytes.
  absl::Status LoadMecariModelBytes(absl::string_view bytes);

  // Finalizes `decompressor` and loads `ja_tenji_whitespace` FlatBuffer bytes.
  absl::Status LoadWhitespaceModelFromDecompressor(
      StreamingXzDecompressor& decompressor);

  // Moves uncompressed `ja_tenji_whitespace.bin` FlatBuffer bytes from `buffer`
  // directly into the engine without copying.
  absl::Status LoadWhitespaceModelFromBuffer(AlignedByteBuffer& buffer);

  // Loads `ja_tenji_whitespace` from either XZ-compressed (`.bin.xz`) or
  // uncompressed (`.bin`) FlatBuffer bytes.
  absl::Status LoadWhitespaceModelBytes(absl::string_view bytes);

  // Moves uncompressed `mecari_pron_aligner.bin` FlatBuffer bytes from `buffer`
  // directly into the engine without copying.
  absl::Status LoadPronAlignerFromBuffer(AlignedByteBuffer& buffer);

  // Loads `mecari_pron_aligner` from either XZ-compressed (`.bin.xz`) or
  // uncompressed (`.bin`) FlatBuffer bytes.
  absl::Status LoadPronAlignerBytes(absl::string_view bytes);

  bool HasMecariModel() const { return mecari_model_ != nullptr; }
  bool HasWhitespaceModel() const { return whitespace_model_ != nullptr; }
  bool HasPronAligner() const { return pron_aligner_ != nullptr; }
  bool IsJapaneseToTenjiReady() const {
    return HasMecariModel() && HasWhitespaceModel();
  }

  // Parses optional mcorpus constraints, normalizes the text, analyzes it with
  // the loaded `mecari_tenji` and `ja_tenji_whitespace` models, and converts it
  // to Tenji Braille along with step-by-step `icu::Edits`, serialized `mcorpus`
  // output, Mecari lattice JSON, and MaxEnt whitespace insertion diagnostics.
  // When `fine_grained_alignment` is true and `HasPronAligner()` holds, uses
  // `PronAlignerData` for per-kanji alignment.
  absl::StatusOr<WebDemoJapaneseToTenjiResult> ConvertJapaneseToTenji(
      absl::string_view raw_input, bool fine_grained_alignment = true,
      bool is_mcorpus = false) const;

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

  absl::Status LoadUncompressedMecariModelBuffer(AlignedByteBuffer aligned_buf);
  absl::Status LoadUncompressedWhitespaceModelBuffer(
      AlignedByteBuffer aligned_buf);
  absl::Status LoadUncompressedPronAlignerBuffer(AlignedByteBuffer aligned_buf);

  std::unique_ptr<MecariModelHolder> mecari_model_;
  std::unique_ptr<WhitespaceModelHolder> whitespace_model_;
  std::unique_ptr<PronAlignerHolder> pron_aligner_;
};

}  // namespace tenji::web_demo

#endif  // TENJI_WEB_DEMO_TENJI_WEB_DEMO_CORE_H_
