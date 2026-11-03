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

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/escaping.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/verifier.h"
#include "lzma.h"
#include "mecari/analyzer_diagnostics.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/lattice_viz.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_type.h"
#include "mecari/util.h"
#include "subako_nlp/maxent/maxent_classifier_data.lite.fbs.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "tenji/japanese_to_tenji.h"
#include "tenji/kana_to_tenji.h"
#include "tenji/tenji_mecari_analyzer.h"
#include "tenji/tenji_mecari_lattice.h"
#include "tenji/tenji_to_kana.h"
#include "tenji/whitespace/tenji_whitespace_model.h"
#include "tenji/whitespace/tenji_whitespace_model_data.lite.fbs.h"
#include "unicode/edits.h"
#include "unicode/utypes.h"

namespace tenji::web_demo {
namespace {

constexpr absl::string_view kXzMagicHeader(
    "\xFD"
    "7zXZ\x00",
    6);
constexpr absl::string_view kFullWidthSpace = "\xE3\x80\x80";  // U+3000 ("　")

// Replaces every ASCII space (' ', 1 byte) in `input` with a full-width
// ideographic space (U+3000, 3 UTF-8 bytes), recording both `widen_edits`
// (`input` -> widened output) and `narrow_edits` (widened output -> `input`).
std::string WidenAsciiSpacesToFullWidth(absl::string_view input,
                                        icu::Edits& widen_edits,
                                        icu::Edits& narrow_edits) {
  std::string out;
  out.reserve(input.size());
  size_t run_start = 0;
  for (size_t i = 0; i < input.size(); ++i) {
    if (input[i] == ' ') {
      if (i > run_start) {
        const size_t len = i - run_start;
        out.append(input.data() + run_start, len);
        widen_edits.addUnchanged(static_cast<int32_t>(len));
        narrow_edits.addUnchanged(static_cast<int32_t>(len));
      }
      out.append(kFullWidthSpace.data(), kFullWidthSpace.size());
      widen_edits.addReplace(1, 3);
      narrow_edits.addReplace(3, 1);
      run_start = i + 1;
    }
  }
  if (run_start < input.size()) {
    const size_t len = input.size() - run_start;
    out.append(input.data() + run_start, len);
    widen_edits.addUnchanged(static_cast<int32_t>(len));
    narrow_edits.addUnchanged(static_cast<int32_t>(len));
  }
  return out;
}

// Replaces every full-width ideographic space (U+3000, 3 UTF-8 bytes) in
// `input` with an ASCII space (' ', 1 byte) so Tenji's rule-based KanaToTenji
// handles full-width spaces identically to ASCII spaces (including trailing
// space stripping after Latin spans), while recording `narrow_edits`.
std::string NarrowFullWidthSpacesToAscii(absl::string_view input,
                                         icu::Edits& narrow_edits) {
  std::string out;
  out.reserve(input.size());
  size_t run_start = 0;
  size_t i = 0;
  while (i < input.size()) {
    if (i + kFullWidthSpace.size() <= input.size() &&
        input.substr(i, kFullWidthSpace.size()) == kFullWidthSpace) {
      if (i > run_start) {
        const size_t len = i - run_start;
        out.append(input.data() + run_start, len);
        narrow_edits.addUnchanged(static_cast<int32_t>(len));
      }
      out.push_back(' ');
      narrow_edits.addReplace(3, 1);
      i += kFullWidthSpace.size();
      run_start = i;
    } else {
      ++i;
    }
  }
  if (run_start < input.size()) {
    const size_t len = input.size() - run_start;
    out.append(input.data() + run_start, len);
    narrow_edits.addUnchanged(static_cast<int32_t>(len));
  }
  return out;
}

size_t MapNarrowedOffsetToOriginal(const icu::Edits& narrow_edits,
                                   size_t narrowed_offset) {
  UErrorCode err = U_ZERO_ERROR;
  icu::Edits::Iterator it = narrow_edits.getFineIterator();
  size_t total_src = 0;
  while (it.next(err)) {
    const size_t src_start = static_cast<size_t>(it.sourceIndex());
    const size_t dst_start = static_cast<size_t>(it.destinationIndex());
    const size_t dst_end = dst_start + static_cast<size_t>(it.newLength());
    total_src = src_start + static_cast<size_t>(it.oldLength());
    if (narrowed_offset <= dst_start) {
      return src_start;
    }
    if (narrowed_offset < dst_end) {
      return src_start + (narrowed_offset - dst_start);
    }
  }
  return total_src;
}

// Owns an 8-byte aligned byte buffer so FlatBuffers fields marked with
// `(force_align: 8)` (such as `PronAlignerDataFbs.fingerprints` and
// `MaxEntClassifierData.keys_index`) remain properly aligned on both 64-bit
// native and 32-bit WebAssembly targets.
class AlignedByteBuffer {
 public:
  AlignedByteBuffer() = default;

  explicit AlignedByteBuffer(absl::string_view bytes) : size_(bytes.size()) {
    const size_t alloc_size = size_ == 0 ? 8 : size_;
    data_ =
        static_cast<uint8_t*>(::operator new(alloc_size, std::align_val_t{8}));
    if (size_ > 0) {
      std::memcpy(data_, bytes.data(), size_);
    }
  }

  ~AlignedByteBuffer() { Reset(); }

  AlignedByteBuffer(const AlignedByteBuffer&) = delete;
  AlignedByteBuffer& operator=(const AlignedByteBuffer&) = delete;

  AlignedByteBuffer(AlignedByteBuffer&& other) noexcept
      : data_(other.data_), size_(other.size_) {
    other.data_ = nullptr;
    other.size_ = 0;
  }

  AlignedByteBuffer& operator=(AlignedByteBuffer&& other) noexcept {
    if (this != &other) {
      Reset();
      data_ = other.data_;
      size_ = other.size_;
      other.data_ = nullptr;
      other.size_ = 0;
    }
    return *this;
  }

  const uint8_t* data() const { return data_; }
  size_t size() const { return size_; }

 private:
  void Reset() {
    if (data_ != nullptr) {
      ::operator delete(data_, std::align_val_t{8});
      data_ = nullptr;
      size_ = 0;
    }
  }

  uint8_t* data_ = nullptr;
  size_t size_ = 0;
};

flatbuffers::Verifier MakeModelVerifier(const uint8_t* data, size_t size) {
  flatbuffers::Verifier::Options opts;
  opts.max_tables = 10'000'000;
  return flatbuffers::Verifier(data, size, opts);
}

absl::Status ValidateLatticePopulatorData(
    const mecari::JapaneseLatticePopulatorData* populator) {
  if (populator == nullptr || populator->dictionary_nested_root() == nullptr ||
      populator->suffix_word_verbalizer_nested_root() == nullptr) {
    return absl::InvalidArgumentError(
        "Mecari model FlatBuffer is missing required lattice populator "
        "tables.");
  }
  return absl::OkStatus();
}

absl::Status ValidateNodeScorerData(
    const mecari::JapaneseFeatureExtractorData* node_scorer) {
  if (node_scorer == nullptr || node_scorer->config() == nullptr ||
      node_scorer->indexer() == nullptr) {
    return absl::InvalidArgumentError(
        "Mecari model FlatBuffer is missing required node scorer tables.");
  }
  return absl::OkStatus();
}

absl::Status ValidateWhitespaceModelData(
    const TenjiWhitespaceModelDataFb* fb_data) {
  if (fb_data == nullptr || fb_data->maxent_classifier() == nullptr) {
    return absl::InvalidArgumentError(
        "Tenji whitespace model FlatBuffer is missing MaxEnt classifier data.");
  }
  const auto* nested_bytes = fb_data->maxent_classifier();
  flatbuffers::Verifier nested_verifier =
      MakeModelVerifier(nested_bytes->data(), nested_bytes->size());
  if (!subako_nlp::VerifyMaxEntClassifierDataBuffer(nested_verifier)) {
    return absl::InvalidArgumentError(
        "Corrupted or invalid nested MaxEntClassifierData FlatBuffer.");
  }
  const subako_nlp::MaxEntClassifierData* maxent_data =
      fb_data->maxent_classifier_nested_root();
  if (maxent_data == nullptr || maxent_data->keys_index() == nullptr ||
      maxent_data->models() == nullptr) {
    return absl::InvalidArgumentError(
        "MaxEntClassifierData FlatBuffer is missing required tables.");
  }
  for (const subako_nlp::MaxEntClassifierModelData* model :
       *maxent_data->models()) {
    if (model == nullptr || model->classes() == nullptr ||
        model->features() == nullptr) {
      return absl::InvalidArgumentError(
          "MaxEntClassifierData contains an incomplete model entry.");
    }
  }
  return absl::OkStatus();
}

}  // namespace

StreamingXzDecompressor::StreamingXzDecompressor(size_t max_decompressed_bytes)
    : max_decompressed_bytes_(max_decompressed_bytes),
      output_(std::make_unique<std::string>()),
      scratch_out_(kDefaultChunkOutBufferSize) {}

StreamingXzDecompressor::~StreamingXzDecompressor() { CloseStream(); }

absl::Status StreamingXzDecompressor::InitIfNeeded() {
  if (!sticky_error_.ok()) return sticky_error_;
  if (finished_) {
    return absl::FailedPreconditionError(
        "StreamingXzDecompressor has already finished.");
  }
  if (initialized_) return absl::OkStatus();
  strm_ = LZMA_STREAM_INIT;
  const lzma_ret ret =
      lzma_stream_decoder(&strm_, kDefaultMaxDecoderMemLimitBytes, /*flags=*/0);
  if (ret != LZMA_OK) {
    lzma_end(&strm_);
    sticky_error_ = absl::InternalError(
        absl::StrCat("lzma_stream_decoder initialization failed: ", ret));
    return sticky_error_;
  }
  initialized_ = true;
  return absl::OkStatus();
}

void StreamingXzDecompressor::CloseStream() {
  if (initialized_) {
    lzma_end(&strm_);
    initialized_ = false;
  }
}

absl::Status StreamingXzDecompressor::FeedChunk(absl::string_view chunk) {
  ABSL_RETURN_IF_ERROR(InitIfNeeded());
  if (chunk.empty()) return absl::OkStatus();
  if (stream_ended_) {
    CloseStream();
    output_.reset();
    sticky_error_ = absl::InvalidArgumentError(
        "Unexpected trailing bytes after XZ stream end.");
    return sticky_error_;
  }

  compressed_bytes_fed_ += chunk.size();
  strm_.next_in = reinterpret_cast<const uint8_t*>(chunk.data());
  strm_.avail_in = chunk.size();

  while (strm_.avail_in > 0) {
    strm_.next_out = scratch_out_.data();
    strm_.avail_out = scratch_out_.size();
    const lzma_ret ret = lzma_code(&strm_, LZMA_RUN);
    const size_t produced = scratch_out_.size() - strm_.avail_out;
    if (produced > 0) {
      if (produced > max_decompressed_bytes_ - output_->size()) {
        CloseStream();
        output_.reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Decompressed XZ model exceeds maximum allowed size.");
        return sticky_error_;
      }
      output_->append(reinterpret_cast<const char*>(scratch_out_.data()),
                      produced);
    }
    if (ret == LZMA_STREAM_END) {
      if (strm_.avail_in > 0) {
        CloseStream();
        output_.reset();
        sticky_error_ = absl::InvalidArgumentError(
            "Unexpected trailing bytes after XZ stream end.");
        return sticky_error_;
      }
      stream_ended_ = true;
      break;
    }
    if (ret != LZMA_OK) {
      CloseStream();
      output_.reset();
      sticky_error_ = absl::InvalidArgumentError(
          absl::StrCat("XZ decompression failed with code: ", ret));
      return sticky_error_;
    }
  }
  return absl::OkStatus();
}

absl::StatusOr<std::unique_ptr<std::string>> StreamingXzDecompressor::Finish() {
  ABSL_RETURN_IF_ERROR(InitIfNeeded());
  if (stream_ended_) {
    CloseStream();
    finished_ = true;
    return std::move(output_);
  }
  strm_.next_in = nullptr;
  strm_.avail_in = 0;

  while (true) {
    strm_.next_out = scratch_out_.data();
    strm_.avail_out = scratch_out_.size();
    const lzma_ret ret = lzma_code(&strm_, LZMA_FINISH);
    const size_t produced = scratch_out_.size() - strm_.avail_out;
    if (produced > 0) {
      if (produced > max_decompressed_bytes_ - output_->size()) {
        CloseStream();
        output_.reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Decompressed XZ model exceeds maximum allowed size.");
        return sticky_error_;
      }
      output_->append(reinterpret_cast<const char*>(scratch_out_.data()),
                      produced);
    }
    if (ret == LZMA_STREAM_END) {
      CloseStream();
      finished_ = true;
      return std::move(output_);
    }
    if (ret != LZMA_OK) {
      CloseStream();
      output_.reset();
      sticky_error_ = absl::InvalidArgumentError(
          absl::StrCat("XZ stream finalization failed with code: ", ret));
      return sticky_error_;
    }
  }
}

// Note: `buffer` is declared before `analyzer`/`model`/`data` so C++ reverse
// member destruction order destroys the FlatBuffer reader before freeing the
// backing memory.
struct TenjiWebDemoEngine::MecariModelHolder {
  AlignedByteBuffer buffer;
  tenji::MecariAnalyzer analyzer;

  MecariModelHolder(AlignedByteBuffer buf,
                    tenji::MecariAnalyzer loaded_analyzer)
      : buffer(std::move(buf)), analyzer(std::move(loaded_analyzer)) {}
};

struct TenjiWebDemoEngine::WhitespaceModelHolder {
  AlignedByteBuffer buffer;
  tenji::TenjiWhitespaceModel<tenji::MecariNode> model;

  WhitespaceModelHolder(
      AlignedByteBuffer buf,
      tenji::TenjiWhitespaceModel<tenji::MecariNode> loaded_model)
      : buffer(std::move(buf)), model(std::move(loaded_model)) {}
};

struct TenjiWebDemoEngine::PronAlignerHolder {
  AlignedByteBuffer buffer;
  mecari::japanese_pron_aligner::PronAlignerData data;

  PronAlignerHolder(AlignedByteBuffer buf,
                    mecari::japanese_pron_aligner::PronAlignerData aligner_data)
      : buffer(std::move(buf)), data(std::move(aligner_data)) {}
};

TenjiWebDemoEngine::TenjiWebDemoEngine() = default;
TenjiWebDemoEngine::~TenjiWebDemoEngine() = default;

absl::Status TenjiWebDemoEngine::LoadMecariModelFromDecompressor(
    StreamingXzDecompressor& decompressor) {
  ABSL_ASSIGN_OR_RETURN(std::unique_ptr<std::string> data_buf,
                        decompressor.Finish());
  return LoadUncompressedMecariModelBytes(*data_buf);
}

absl::Status TenjiWebDemoEngine::LoadMecariModelBytes(absl::string_view bytes) {
  if (bytes.empty()) {
    return absl::InvalidArgumentError("Mecari model buffer is empty.");
  }
  if (absl::StartsWith(bytes, kXzMagicHeader)) {
    StreamingXzDecompressor decompressor;
    ABSL_RETURN_IF_ERROR(decompressor.FeedChunk(bytes));
    return LoadMecariModelFromDecompressor(decompressor);
  }
  return LoadUncompressedMecariModelBytes(bytes);
}

absl::Status TenjiWebDemoEngine::LoadUncompressedMecariModelBytes(
    absl::string_view bytes) {
  if (bytes.size() <
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength + 4) {
    return absl::InvalidArgumentError("Mecari model FlatBuffer is too small.");
  }
  AlignedByteBuffer aligned_buf(bytes);
  const absl::string_view identifier(
      flatbuffers::GetBufferIdentifier(aligned_buf.data()),
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength);
  if (identifier !=
      mecari::JapaneseAnalyzerWithLinearNodeScorerDataIdentifier()) {
    return absl::InvalidArgumentError(
        absl::StrCat("Unsupported Mecari model FlatBuffer identifier: ",
                     absl::CHexEscape(identifier)));
  }

  flatbuffers::Verifier verifier =
      MakeModelVerifier(aligned_buf.data(), aligned_buf.size());
  if (!mecari::VerifyJapaneseAnalyzerWithLinearNodeScorerDataBuffer(verifier)) {
    return absl::InvalidArgumentError(
        "Corrupted or invalid Mecari linear model FlatBuffer.");
  }
  const auto* model_data =
      mecari::GetJapaneseAnalyzerWithLinearNodeScorerData(aligned_buf.data());
  ABSL_RETURN_IF_ERROR(ValidateLatticePopulatorData(
      model_data != nullptr ? model_data->lattice_populator_nested_root()
                            : nullptr));
  ABSL_RETURN_IF_ERROR(ValidateNodeScorerData(
      model_data != nullptr ? model_data->node_scorer_nested_root() : nullptr));

  ABSL_ASSIGN_OR_RETURN(
      tenji::MecariAnalyzerOwnedResources resources,
      tenji::MecariAnalyzerOwnedResources::BuildFromRoot(aligned_buf.data()));
  tenji::MecariAnalyzer analyzer(std::move(resources));
  ABSL_RETURN_IF_ERROR(analyzer.status());
  if (analyzer.pron_type() != mecari::PronType::kTenji) {
    return absl::InvalidArgumentError(
        "Loaded Mecari model is not a Tenji pronunciation model "
        "(expected PronType::kTenji).");
  }

  mecari_model_ = std::make_unique<MecariModelHolder>(std::move(aligned_buf),
                                                      std::move(analyzer));
  return absl::OkStatus();
}

absl::Status TenjiWebDemoEngine::LoadWhitespaceModelFromDecompressor(
    StreamingXzDecompressor& decompressor) {
  ABSL_ASSIGN_OR_RETURN(std::unique_ptr<std::string> data_buf,
                        decompressor.Finish());
  return LoadUncompressedWhitespaceModelBytes(*data_buf);
}

absl::Status TenjiWebDemoEngine::LoadWhitespaceModelBytes(
    absl::string_view bytes) {
  if (bytes.empty()) {
    return absl::InvalidArgumentError(
        "Tenji whitespace model buffer is empty.");
  }
  if (absl::StartsWith(bytes, kXzMagicHeader)) {
    StreamingXzDecompressor decompressor;
    ABSL_RETURN_IF_ERROR(decompressor.FeedChunk(bytes));
    return LoadWhitespaceModelFromDecompressor(decompressor);
  }
  return LoadUncompressedWhitespaceModelBytes(bytes);
}

absl::Status TenjiWebDemoEngine::LoadUncompressedWhitespaceModelBytes(
    absl::string_view bytes) {
  if (bytes.size() <
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength + 4) {
    return absl::InvalidArgumentError(
        "Tenji whitespace model FlatBuffer is too small.");
  }
  AlignedByteBuffer aligned_buf(bytes);
  const absl::string_view identifier(
      flatbuffers::GetBufferIdentifier(aligned_buf.data()),
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength);
  if (identifier != TenjiWhitespaceModelDataFbIdentifier()) {
    return absl::InvalidArgumentError(absl::StrCat(
        "Unsupported Tenji whitespace model FlatBuffer identifier: ",
        absl::CHexEscape(identifier)));
  }

  flatbuffers::Verifier verifier =
      MakeModelVerifier(aligned_buf.data(), aligned_buf.size());
  if (!VerifyTenjiWhitespaceModelDataFbBuffer(verifier)) {
    return absl::InvalidArgumentError(
        "Corrupted or invalid Tenji whitespace model FlatBuffer.");
  }
  const TenjiWhitespaceModelDataFb* fb_data =
      GetTenjiWhitespaceModelDataFb(aligned_buf.data());
  ABSL_RETURN_IF_ERROR(ValidateWhitespaceModelData(fb_data));

  ABSL_ASSIGN_OR_RETURN(
      tenji::TenjiWhitespaceModel<tenji::MecariNode> model,
      tenji::TenjiWhitespaceModel<tenji::MecariNode>::Create(*fb_data));
  whitespace_model_ = std::make_unique<WhitespaceModelHolder>(
      std::move(aligned_buf), std::move(model));
  return absl::OkStatus();
}

absl::Status TenjiWebDemoEngine::LoadPronAlignerBytes(absl::string_view bytes) {
  if (bytes.empty()) {
    return absl::InvalidArgumentError("PronAligner model buffer is empty.");
  }
  if (absl::StartsWith(bytes, kXzMagicHeader)) {
    StreamingXzDecompressor decompressor;
    ABSL_RETURN_IF_ERROR(decompressor.FeedChunk(bytes));
    ABSL_ASSIGN_OR_RETURN(std::unique_ptr<std::string> data_buf,
                          decompressor.Finish());
    return LoadUncompressedPronAlignerBytes(*data_buf);
  }
  return LoadUncompressedPronAlignerBytes(bytes);
}

absl::Status TenjiWebDemoEngine::LoadUncompressedPronAlignerBytes(
    absl::string_view bytes) {
  AlignedByteBuffer aligned_buf(bytes);
  ABSL_ASSIGN_OR_RETURN(
      mecari::japanese_pron_aligner::PronAlignerData aligner_data,
      mecari::japanese_pron_aligner::PronAlignerData::FromFlatBuffer(
          absl::MakeConstSpan(aligned_buf.data(), aligned_buf.size())));
  pron_aligner_ = std::make_unique<PronAlignerHolder>(std::move(aligned_buf),
                                                      std::move(aligner_data));
  return absl::OkStatus();
}

absl::StatusOr<WebDemoJapaneseToTenjiResult>
TenjiWebDemoEngine::ConvertJapaneseToTenji(absl::string_view raw_input,
                                           bool fine_grained_alignment) const {
  if (mecari_model_ == nullptr) {
    return absl::FailedPreconditionError("Mecari Tenji model is not loaded.");
  }
  if (whitespace_model_ == nullptr) {
    return absl::FailedPreconditionError(
        "Tenji whitespace model is not loaded.");
  }

  WebDemoJapaneseToTenjiResult result;
  ABSL_ASSIGN_OR_RETURN(
      result.normalized_text,
      tenji::NormalizeInput(raw_input, &result.normalization_edits));
  result.has_normalization_changes =
      static_cast<bool>(result.normalization_edits.hasChanges());

  // `NormalizeInput` preserves trailing whitespace (`for_braille = true`),
  // whereas `MecariLattice` expects trailing whitespace to be stripped and
  // reattached by `JapaneseToKanaForTenjiFromMecariPath`.
  const absl::string_view lattice_input =
      mecari_util::StripTrailingWhitespace(result.normalized_text);
  icu::Edits ja_to_ascii_kana_edits = result.normalization_edits;
  std::string ascii_spaced_kana;

  if (lattice_input.empty()) {
    ascii_spaced_kana = result.normalized_text;
  } else {
    mecari::AnalyzerDiagnostics diagnostics;
    tenji::MecariLattice lattice(/*debug=*/true);
    ABSL_ASSIGN_OR_RETURN(
        std::vector<tenji::MecariNode*> best_path,
        mecari_model_->analyzer.Analyze(lattice_input, &lattice, &diagnostics));
    ABSL_RETURN_IF_ERROR(mecari_model_->analyzer.PredictAccents(
        &lattice, best_path, &diagnostics));
    result.lattice_json =
        mecari::LatticeToVizJson(lattice, absl::MakeConstSpan(best_path));

    const mecari::japanese_pron_aligner::PronAlignerData* aligner_ptr =
        (fine_grained_alignment && pron_aligner_ != nullptr)
            ? &pron_aligner_->data
            : nullptr;
    ABSL_ASSIGN_OR_RETURN(
        ascii_spaced_kana,
        tenji::JapaneseToKanaForTenjiFromMecariPath<tenji::MecariNode>(
            lattice.text(), absl::MakeConstSpan(best_path),
            whitespace_model_->model, &result.whitespace_diagnostics,
            aligner_ptr, &ja_to_ascii_kana_edits,
            absl::string_view(result.normalized_text)
                .substr(lattice_input.size())));
  }

  icu::Edits ascii_kana_to_tenji_edits;
  ascii_kana_to_tenji_edits.addUnchanged(
      static_cast<int32_t>(ascii_spaced_kana.size()));
  ABSL_ASSIGN_OR_RETURN(
      result.tenji,
      tenji::KanaToTenji(ascii_spaced_kana, &ascii_kana_to_tenji_edits));
  ABSL_ASSIGN_OR_RETURN(result.ja_to_tenji_edits,
                        subako_nlp::ComposeEdits(ja_to_ascii_kana_edits,
                                                 ascii_kana_to_tenji_edits));

  icu::Edits widen_spaces_edits;
  icu::Edits narrow_spaces_edits;
  result.spaced_kana = WidenAsciiSpacesToFullWidth(
      ascii_spaced_kana, widen_spaces_edits, narrow_spaces_edits);
  ABSL_ASSIGN_OR_RETURN(
      result.ja_to_kana_edits,
      subako_nlp::ComposeEdits(ja_to_ascii_kana_edits, widen_spaces_edits));
  ABSL_ASSIGN_OR_RETURN(
      result.kana_to_tenji_edits,
      subako_nlp::ComposeEdits(narrow_spaces_edits, ascii_kana_to_tenji_edits));
  return result;
}

absl::StatusOr<WebDemoTextConversionResult>
TenjiWebDemoEngine::ConvertKanaToTenji(absl::string_view kana_input) {
  WebDemoTextConversionResult result;
  icu::Edits narrow_edits;
  const std::string normalized_kana =
      NarrowFullWidthSpacesToAscii(kana_input, narrow_edits);

  absl::string_view remaining = normalized_kana;
  size_t narrowed_supported_prefix = 0;
  while (!remaining.empty()) {
    if (remaining[0] == '\n') {
      remaining.remove_prefix(1);
      narrowed_supported_prefix += 1;
      continue;
    }
    if (absl::StartsWith(remaining, "\r\n")) {
      remaining.remove_prefix(2);
      narrowed_supported_prefix += 2;
      continue;
    }
    const size_t step = tenji::KanaToTenjiSupportedPrefixLen(remaining);
    if (step == 0) {
      break;
    }
    remaining.remove_prefix(step);
    narrowed_supported_prefix += step;
  }

  icu::Edits tenji_edits;
  tenji_edits.addUnchanged(static_cast<int32_t>(normalized_kana.size()));
  ABSL_ASSIGN_OR_RETURN(result.output,
                        tenji::KanaToTenji(normalized_kana, &tenji_edits));
  ABSL_ASSIGN_OR_RETURN(result.edits,
                        subako_nlp::ComposeEdits(narrow_edits, tenji_edits));

  size_t supported_prefix =
      MapNarrowedOffsetToOriginal(narrow_edits, narrowed_supported_prefix);
  UErrorCode icu_err = U_ZERO_ERROR;
  icu::Edits::Iterator it = result.edits.getFineIterator();
  while (it.next(icu_err)) {
    if (it.oldLength() > 0 && it.newLength() == 0) {
      const size_t src_idx = static_cast<size_t>(it.sourceIndex());
      if (src_idx < supported_prefix) {
        supported_prefix = src_idx;
      }
      break;
    }
  }
  result.supported_prefix_bytes = supported_prefix;
  return result;
}

absl::StatusOr<WebDemoTextConversionResult>
TenjiWebDemoEngine::ConvertTenjiToHiragana(absl::string_view tenji_input) {
  WebDemoTextConversionResult result;
  result.supported_prefix_bytes = tenji_input.size();
  ABSL_ASSIGN_OR_RETURN(result.output,
                        tenji::TenjiToHiragana(tenji_input, &result.edits));
  return result;
}

}  // namespace tenji::web_demo
