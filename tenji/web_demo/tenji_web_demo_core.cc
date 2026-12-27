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
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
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
#include "absl/strings/strip.h"
#include "absl/types/span.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/verifier.h"
#include "lzma.h"
#include "mecari/analyzer_diagnostics.h"
#include "mecari/corpus.pb.h"
#include "mecari/detokenizer.h"
#include "mecari/japanese_feature_extractor.lite.fbs.h"
#include "mecari/japanese_lattice_populator.lite.fbs.h"
#include "mecari/japanese_mcorpus_format.h"
#include "mecari/japanese_model_linear_pron_only.lite.fbs.h"
#include "mecari/japanese_nodes_to_sentence.h"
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

constexpr size_t kMinBufferGrowthBytes = 64 * 1024;
constexpr size_t kMaxLinearGrowthStepBytes = 4 * 1024 * 1024;

size_t AlignOffset16(const uint8_t* raw) {
  const uintptr_t addr = reinterpret_cast<uintptr_t>(raw);
  return (AlignedByteBuffer::kAlignment -
          (addr % AlignedByteBuffer::kAlignment)) %
         AlignedByteBuffer::kAlignment;
}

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

// Map token boundaries through the same whole-sentence edits used for
// alignment. Normalizing tokens separately would alter spaces between annotated
// words.
absl::StatusOr<mecari::AnnotatedSentence> MapMcorpusConstraints(
    const mecari::AnnotatedSentence& source, absl::string_view lattice_input,
    const icu::Edits& edits) {
  mecari::AnnotatedSentence result;
  auto it = edits.getFineIterator();
  size_t source_end = 0;
  size_t previous_end = 0;
  for (const mecari::Token& token : source.tokens()) {
    source_end += token.surface().size();
    if (token.token_type() == mecari::Token::LITERAL &&
        mecari_util::StripWhitespace(token.surface()).empty()) {
      continue;
    }
    ABSL_ASSIGN_OR_RETURN(const int mapped_end,
                          subako_nlp::MapForward(it, source_end));
    // Leave separators for the following token. A trailing separator has
    // already been excluded from lattice_input but is still in source_text.
    const size_t end = std::min<size_t>(mapped_end, lattice_input.size());
    absl::string_view surface = mecari_util::StripTrailingWhitespace(
        lattice_input.substr(previous_end, end - previous_end));
    if (surface.empty()) {
      if (token.token_type() == mecari::Token::LITERAL) continue;
      return absl::InvalidArgumentError(
          "An mcorpus constraint needs text. Annotate a word or punctuation "
          "instead of an empty or whitespace-only span.");
    }
    for (const mecari::Token::PronPart& part : token.pron_parts()) {
      if (part.pron().empty()) {
        return absl::InvalidArgumentError(
            "An mcorpus pronunciation part must be non-empty.");
      }
      if (part.pron().size() > std::numeric_limits<uint16_t>::max()) {
        return absl::InvalidArgumentError(
            "An mcorpus pronunciation part exceeds the maximum supported "
            "length.");
      }
    }
    const bool has_preceding_space =
        previous_end != 0 && surface.front() == ' ';
    previous_end += surface.size();
    mecari::Token& mapped = *result.add_tokens();
    mapped = token;
    // Compound spans allow internal word boundaries and predict pronunciations
    // for unannotated text rather than emitting literal '*' placeholders.
    mapped.set_token_type(mecari::Token::COMPOUND);
    if (has_preceding_space) {
      mapped.set_has_preceding_space(true);
      surface.remove_prefix(1);
    }
    mapped.set_surface(surface);
  }
  return result;
}

}  // namespace

AlignedByteBuffer::~AlignedByteBuffer() { Reset(); }

AlignedByteBuffer& AlignedByteBuffer::operator=(
    AlignedByteBuffer&& other) noexcept {
  if (this != &other) {
    Reset();
    raw_ = std::exchange(other.raw_, nullptr);
    offset_ = std::exchange(other.offset_, 0);
    size_ = std::exchange(other.size_, 0);
    capacity_ = std::exchange(other.capacity_, 0);
  }
  return *this;
}

absl::StatusOr<AlignedByteBuffer> AlignedByteBuffer::CopyFrom(
    absl::string_view bytes) {
  AlignedByteBuffer buf;
  if (!bytes.empty()) {
    if (!buf.Reserve(bytes.size())) {
      return absl::ResourceExhaustedError(
          "Out of memory allocating aligned buffer.");
    }
    std::memcpy(buf.raw_ + buf.offset_, bytes.data(), bytes.size());
    buf.size_ = bytes.size();
  }
  return buf;
}

bool AlignedByteBuffer::ReallocTo(size_t new_capacity) {
  if (new_capacity < size_ ||
      new_capacity > std::numeric_limits<size_t>::max() - kAlignment) {
    return false;
  }
  const size_t alloc_bytes = new_capacity + kAlignment;
  uint8_t* new_raw = static_cast<uint8_t*>(std::realloc(raw_, alloc_bytes));
  if (new_raw == nullptr) {
    return false;
  }
  const size_t new_offset = AlignOffset16(new_raw);
  if (new_offset != offset_ && size_ > 0) {
    std::memmove(new_raw + new_offset, new_raw + offset_, size_);
  }
  raw_ = new_raw;
  offset_ = new_offset;
  capacity_ = new_capacity;
  return true;
}

bool AlignedByteBuffer::Reserve(size_t min_capacity) {
  if (min_capacity <= capacity_) {
    return true;
  }
  return ReallocTo(min_capacity);
}

bool AlignedByteBuffer::Append(const uint8_t* bytes, size_t len,
                               size_t max_capacity) {
  if (len == 0) {
    return true;
  }
  if (bytes == nullptr || size_ > max_capacity || len > max_capacity - size_) {
    return false;
  }
  const size_t needed = size_ + len;
  if (needed > capacity_) {
    const size_t step = std::min(capacity_, kMaxLinearGrowthStepBytes);
    size_t next_cap =
        capacity_ == 0 ? std::max(needed, kMinBufferGrowthBytes)
                       : (capacity_ > max_capacity - step ? max_capacity
                                                          : capacity_ + step);
    next_cap = std::max(next_cap, needed);
    next_cap = std::min(next_cap, max_capacity);
    if (!ReallocTo(next_cap)) {
      return false;
    }
  }
  std::memcpy(raw_ + offset_ + size_, bytes, len);
  size_ += len;
  return true;
}

void AlignedByteBuffer::ShrinkToFit() {
  if (size_ == 0) {
    Reset();
    return;
  }
  if (capacity_ > size_) {
    // Best-effort trim; ignore allocation failure and retain existing buffer.
    (void)ReallocTo(size_);
  }
}

void AlignedByteBuffer::Reset() {
  if (raw_ != nullptr) {
    std::free(raw_);
    raw_ = nullptr;
  }
  offset_ = 0;
  size_ = 0;
  capacity_ = 0;
}

StreamingXzDecompressor::StreamingXzDecompressor(size_t max_decompressed_bytes)
    : max_decompressed_bytes_(max_decompressed_bytes),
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
  if (!sticky_error_.ok()) return sticky_error_;
  if (finished_) {
    return absl::FailedPreconditionError(
        "StreamingXzDecompressor has already finished.");
  }
  if (chunk.empty()) {
    return stream_ended_ ? absl::OkStatus() : InitIfNeeded();
  }
  if (stream_ended_) {
    CloseStream();
    output_.Reset();
    sticky_error_ = absl::InvalidArgumentError(
        "Unexpected trailing bytes after XZ stream end.");
    return sticky_error_;
  }
  ABSL_RETURN_IF_ERROR(InitIfNeeded());

  compressed_bytes_fed_ += chunk.size();
  strm_.next_in = reinterpret_cast<const uint8_t*>(chunk.data());
  strm_.avail_in = chunk.size();

  while (strm_.avail_in > 0) {
    strm_.next_out = scratch_out_.data();
    strm_.avail_out = scratch_out_.size();
    const lzma_ret ret = lzma_code(&strm_, LZMA_RUN);
    const size_t produced = scratch_out_.size() - strm_.avail_out;
    if (produced > 0) {
      if (produced > max_decompressed_bytes_ - output_.size()) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Decompressed XZ model exceeds maximum allowed size.");
        return sticky_error_;
      }
      if (!output_.Append(scratch_out_.data(), produced,
                          max_decompressed_bytes_)) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Out of memory while decompressing XZ model.");
        return sticky_error_;
      }
    }
    if (ret == LZMA_STREAM_END) {
      if (strm_.avail_in > 0) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::InvalidArgumentError(
            "Unexpected trailing bytes after XZ stream end.");
        return sticky_error_;
      }
      CloseStream();
      stream_ended_ = true;
      break;
    }
    if (ret != LZMA_OK) {
      CloseStream();
      output_.Reset();
      sticky_error_ = absl::InvalidArgumentError(
          absl::StrCat("XZ decompression failed with code: ", ret));
      return sticky_error_;
    }
  }
  return absl::OkStatus();
}

absl::StatusOr<AlignedByteBuffer> StreamingXzDecompressor::Finish() {
  if (!sticky_error_.ok()) return sticky_error_;
  if (finished_) {
    return absl::FailedPreconditionError(
        "StreamingXzDecompressor has already finished.");
  }
  if (stream_ended_) {
    CloseStream();
    scratch_out_.clear();
    scratch_out_.shrink_to_fit();
    output_.ShrinkToFit();
    finished_ = true;
    return std::move(output_);
  }
  ABSL_RETURN_IF_ERROR(InitIfNeeded());
  strm_.next_in = nullptr;
  strm_.avail_in = 0;

  while (true) {
    strm_.next_out = scratch_out_.data();
    strm_.avail_out = scratch_out_.size();
    const lzma_ret ret = lzma_code(&strm_, LZMA_FINISH);
    const size_t produced = scratch_out_.size() - strm_.avail_out;
    if (produced > 0) {
      if (produced > max_decompressed_bytes_ - output_.size()) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Decompressed XZ model exceeds maximum allowed size.");
        return sticky_error_;
      }
      if (!output_.Append(scratch_out_.data(), produced,
                          max_decompressed_bytes_)) {
        CloseStream();
        output_.Reset();
        sticky_error_ = absl::ResourceExhaustedError(
            "Out of memory while decompressing XZ model.");
        return sticky_error_;
      }
    }
    if (ret == LZMA_STREAM_END) {
      CloseStream();
      scratch_out_.clear();
      scratch_out_.shrink_to_fit();
      output_.ShrinkToFit();
      finished_ = true;
      return std::move(output_);
    }
    if (ret != LZMA_OK) {
      CloseStream();
      output_.Reset();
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
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer data_buf, decompressor.Finish());
  return LoadUncompressedMecariModelBuffer(std::move(data_buf));
}

absl::Status TenjiWebDemoEngine::LoadMecariModelFromBuffer(
    AlignedByteBuffer& buffer) {
  if (buffer.empty()) {
    return absl::InvalidArgumentError("Mecari model buffer is empty.");
  }
  buffer.ShrinkToFit();
  AlignedByteBuffer owned = std::move(buffer);
  return LoadUncompressedMecariModelBuffer(std::move(owned));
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
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer aligned_buf,
                        AlignedByteBuffer::CopyFrom(bytes));
  return LoadUncompressedMecariModelBuffer(std::move(aligned_buf));
}

absl::Status TenjiWebDemoEngine::LoadUncompressedMecariModelBuffer(
    AlignedByteBuffer aligned_buf) {
  if (aligned_buf.size() <
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength + 4) {
    return absl::InvalidArgumentError("Mecari model FlatBuffer is too small.");
  }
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
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer data_buf, decompressor.Finish());
  return LoadUncompressedWhitespaceModelBuffer(std::move(data_buf));
}

absl::Status TenjiWebDemoEngine::LoadWhitespaceModelFromBuffer(
    AlignedByteBuffer& buffer) {
  if (buffer.empty()) {
    return absl::InvalidArgumentError(
        "Tenji whitespace model buffer is empty.");
  }
  buffer.ShrinkToFit();
  AlignedByteBuffer owned = std::move(buffer);
  return LoadUncompressedWhitespaceModelBuffer(std::move(owned));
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
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer aligned_buf,
                        AlignedByteBuffer::CopyFrom(bytes));
  return LoadUncompressedWhitespaceModelBuffer(std::move(aligned_buf));
}

absl::Status TenjiWebDemoEngine::LoadUncompressedWhitespaceModelBuffer(
    AlignedByteBuffer aligned_buf) {
  if (aligned_buf.size() <
      flatbuffers::FlatBufferBuilder::kFileIdentifierLength + 4) {
    return absl::InvalidArgumentError(
        "Tenji whitespace model FlatBuffer is too small.");
  }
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

absl::Status TenjiWebDemoEngine::LoadPronAlignerFromBuffer(
    AlignedByteBuffer& buffer) {
  if (buffer.empty()) {
    return absl::InvalidArgumentError("PronAligner model buffer is empty.");
  }
  buffer.ShrinkToFit();
  AlignedByteBuffer owned = std::move(buffer);
  return LoadUncompressedPronAlignerBuffer(std::move(owned));
}

absl::Status TenjiWebDemoEngine::LoadPronAlignerBytes(absl::string_view bytes) {
  if (bytes.empty()) {
    return absl::InvalidArgumentError("PronAligner model buffer is empty.");
  }
  if (absl::StartsWith(bytes, kXzMagicHeader)) {
    StreamingXzDecompressor decompressor;
    ABSL_RETURN_IF_ERROR(decompressor.FeedChunk(bytes));
    ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer data_buf, decompressor.Finish());
    return LoadUncompressedPronAlignerBuffer(std::move(data_buf));
  }
  ABSL_ASSIGN_OR_RETURN(AlignedByteBuffer aligned_buf,
                        AlignedByteBuffer::CopyFrom(bytes));
  return LoadUncompressedPronAlignerBuffer(std::move(aligned_buf));
}

absl::Status TenjiWebDemoEngine::LoadUncompressedPronAlignerBuffer(
    AlignedByteBuffer aligned_buf) {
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
                                           bool fine_grained_alignment,
                                           bool is_mcorpus) const {
  if (mecari_model_ == nullptr) {
    return absl::FailedPreconditionError("Mecari Tenji model is not loaded.");
  }
  if (whitespace_model_ == nullptr) {
    return absl::FailedPreconditionError(
        "Tenji whitespace model is not loaded.");
  }

  WebDemoJapaneseToTenjiResult result;
  mecari::AnnotatedSentence raw_annotation;
  if (is_mcorpus) {
    ABSL_ASSIGN_OR_RETURN(
        raw_annotation, mecari::ParseMcorpusSentenceWithRawSurfaces(raw_input));
    result.source_text = mecari::Detokenize(raw_annotation);
  } else {
    result.source_text = std::string(raw_input);
  }

  ABSL_ASSIGN_OR_RETURN(
      result.normalized_text,
      tenji::NormalizeInput(result.source_text, &result.normalization_edits));
  result.has_normalization_changes =
      static_cast<bool>(result.normalization_edits.hasChanges());

  // `NormalizeInput` preserves trailing whitespace (`for_braille = true`),
  // whereas `MecariLattice` expects trailing whitespace to be stripped and
  // reattached by `JapaneseToKanaForTenjiFromMecariPath`.
  const absl::string_view lattice_input =
      mecari_util::StripTrailingWhitespace(result.normalized_text);
  mecari::AnnotatedSentence annotation;
  if (is_mcorpus) {
    ABSL_ASSIGN_OR_RETURN(annotation,
                          MapMcorpusConstraints(raw_annotation, lattice_input,
                                                result.normalization_edits));
  }
  icu::Edits ja_to_ascii_kana_edits = result.normalization_edits;
  std::string ascii_spaced_kana;

  if (lattice_input.empty()) {
    ascii_spaced_kana = result.normalized_text;
  } else {
    mecari::AnalyzerDiagnostics diagnostics;
    tenji::MecariLattice lattice(/*debug=*/true);
    ABSL_ASSIGN_OR_RETURN(std::vector<tenji::MecariNode*> best_path,
                          is_mcorpus
                              ? mecari_model_->analyzer.Analyze(
                                    annotation, &lattice, &diagnostics)
                              : mecari_model_->analyzer.Analyze(
                                    lattice_input, &lattice, &diagnostics));
    ABSL_RETURN_IF_ERROR(mecari_model_->analyzer.PredictAccents(
        &lattice, best_path, &diagnostics));
    result.lattice_json =
        mecari::LatticeToVizJson(lattice, absl::MakeConstSpan(best_path));
    result.sentence_text = std::string(lattice.utf8_text());

    mecari::AnnotatedSentence sentence;
    ABSL_RETURN_IF_ERROR(mecari::PopulateAnalyzerResult(
        lattice.text(), best_path, &sentence, /*use_oracle_accent=*/false));
    for (int i = 0; i < sentence.tokens_size(); ++i) {
      mecari::Token& token = *sentence.mutable_tokens(i);
      const absl::string_view trimmed =
          mecari_util::StripLeadingWhitespace(token.surface());
      if (trimmed.size() != token.surface().size()) {
        if (i > 0) {
          token.set_has_preceding_space(true);
        }
        token.set_surface(std::string(trimmed));
      }
      if (i == 0) {
        token.set_has_preceding_space(false);
      }
    }
    ABSL_ASSIGN_OR_RETURN(const std::string mcorpus_line,
                          mecari::SerializeMcorpusLine(sentence));
    result.mcorpus = absl::StripSuffix(mcorpus_line, "\n");

    // An inserted constraint node following a line break, full-width space, or
    // multiple spaces can include leading whitespace in its surface. Move that
    // whitespace out of `surface()` (keeping `begin()` intact) so Tenji
    // preserves it in `spaced_kana` and `tenji` and does not insert a duplicate
    // space before it.
    std::vector<tenji::MecariNode> cleaned_nodes;
    std::vector<const tenji::MecariNode*> tenji_path;
    tenji_path.reserve(best_path.size());
    size_t needs_clean_count = 0;
    for (const tenji::MecariNode* node : best_path) {
      const absl::string_view trimmed =
          mecari_util::StripLeadingWhitespace(node->surface());
      if (!trimmed.empty() && trimmed.size() != node->surface().size()) {
        ++needs_clean_count;
      }
    }
    cleaned_nodes.reserve(needs_clean_count);
    for (const tenji::MecariNode* node : best_path) {
      const absl::string_view trimmed =
          mecari_util::StripLeadingWhitespace(node->surface());
      if (!trimmed.empty() && trimmed.size() != node->surface().size()) {
        tenji::MecariNode& copy =
            cleaned_nodes.emplace_back(trimmed, node->begin(), node->end());
        copy.subnodes = node->subnodes;
        copy.attribute = node->attribute;
        copy.tags_mask = node->tags_mask;
        copy.semiotic_type = node->semiotic_type;
        tenji_path.push_back(&copy);
      } else {
        tenji_path.push_back(node);
      }
    }

    const mecari::japanese_pron_aligner::PronAlignerData* aligner_ptr =
        (fine_grained_alignment && pron_aligner_ != nullptr)
            ? &pron_aligner_->data
            : nullptr;
    ABSL_ASSIGN_OR_RETURN(
        ascii_spaced_kana,
        tenji::JapaneseToKanaForTenjiFromMecariPath<tenji::MecariNode>(
            lattice.text(), absl::MakeConstSpan(tenji_path),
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
