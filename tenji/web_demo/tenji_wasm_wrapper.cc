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

#include <emscripten/bind.h>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "mecari/web_demo/wasm_icu_init.h"
#include "tenji/web_demo/tenji_web_demo_core.h"
#include "unicode/edits.h"
#include "unicode/utypes.h"

namespace {

using ::mecari::web_demo::EnsureIcuDataInitialized;
using ::tenji::web_demo::AlignedByteBuffer;
using ::tenji::web_demo::StreamingXzDecompressor;
using ::tenji::web_demo::TenjiWebDemoEngine;
using ::tenji::web_demo::WebDemoJapaneseToTenjiResult;
using ::tenji::web_demo::WebDemoTextConversionResult;

uintptr_t AllocBuffer(size_t size) {
  return reinterpret_cast<uintptr_t>(std::malloc(size == 0 ? 1 : size));
}

void FreeBuffer(uintptr_t ptr) { std::free(reinterpret_cast<void*>(ptr)); }

template <typename T>
emscripten::class_<absl::StatusOr<T>> RegisterStatusOr(const char* name) {
  using StatusOrType = absl::StatusOr<T>;
  return emscripten::class_<StatusOrType>(name)
      .property(
          "ok", +[](const StatusOrType& status_or) { return status_or.ok(); })
      .property(
          "status",
          +[](const StatusOrType& status_or) { return status_or.status(); })
      .property(
          "value",
          +[](const StatusOrType& status_or) { return status_or.value(); });
}

}  // namespace

EMSCRIPTEN_BINDINGS(TenjiWebDemo) {
  (void)EnsureIcuDataInitialized();

  emscripten::function("AllocBuffer", &AllocBuffer);
  emscripten::function("FreeBuffer", &FreeBuffer);

  emscripten::class_<absl::Status>("Status")
      .property(
          "ok", +[](const absl::Status& status) { return status.ok(); })
      .property(
          "message", +[](const absl::Status& status) {
            return std::string(status.message());
          });

  RegisterStatusOr<bool>("StatusOrBool");
  RegisterStatusOr<WebDemoJapaneseToTenjiResult>(
      "StatusOrJapaneseToTenjiResult");
  RegisterStatusOr<WebDemoTextConversionResult>("StatusOrTextConversionResult");

  emscripten::class_<icu::Edits::Iterator>("IcuEditsIterator")
      .function(
          "next",
          +[](icu::Edits::Iterator& iterator) -> absl::StatusOr<bool> {
            UErrorCode error = U_ZERO_ERROR;
            const bool result = static_cast<bool>(iterator.next(error));
            if (U_FAILURE(error)) {
              return absl::InternalError(u_errorName(error));
            }
            return result;
          })
      .function(
          "hasChange",
          +[](const icu::Edits::Iterator& iter) -> bool {
            return static_cast<bool>(iter.hasChange());
          })
      .function("sourceIndex", &icu::Edits::Iterator::sourceIndex)
      .function("oldLength", &icu::Edits::Iterator::oldLength)
      .function("destinationIndex", &icu::Edits::Iterator::destinationIndex)
      .function("newLength", &icu::Edits::Iterator::newLength);

  emscripten::class_<icu::Edits>("IcuEdits")
      .function("getFineIterator", &icu::Edits::getFineIterator);

  emscripten::class_<WebDemoJapaneseToTenjiResult>(
      "WebDemoJapaneseToTenjiResult")
      .property("sourceText", &WebDemoJapaneseToTenjiResult::source_text)
      .property("normalizedText",
                &WebDemoJapaneseToTenjiResult::normalized_text)
      .property("normalizationEdits",
                &WebDemoJapaneseToTenjiResult::normalization_edits)
      .property("hasNormalizationChanges",
                &WebDemoJapaneseToTenjiResult::has_normalization_changes)
      .property("spacedKana", &WebDemoJapaneseToTenjiResult::spaced_kana)
      .property("jaToKanaEdits",
                &WebDemoJapaneseToTenjiResult::ja_to_kana_edits)
      .property("tenji", &WebDemoJapaneseToTenjiResult::tenji)
      .property("kanaToTenjiEdits",
                &WebDemoJapaneseToTenjiResult::kana_to_tenji_edits)
      .property("jaToTenjiEdits",
                &WebDemoJapaneseToTenjiResult::ja_to_tenji_edits)
      .property("sentenceText", &WebDemoJapaneseToTenjiResult::sentence_text)
      .property("mcorpus", &WebDemoJapaneseToTenjiResult::mcorpus)
      .property("latticeJson", &WebDemoJapaneseToTenjiResult::lattice_json)
      .property("whitespaceDiagnostics",
                &WebDemoJapaneseToTenjiResult::whitespace_diagnostics);

  emscripten::class_<WebDemoTextConversionResult>("WebDemoTextConversionResult")
      .property("output", &WebDemoTextConversionResult::output)
      .property("edits", &WebDemoTextConversionResult::edits)
      .property(
          "supportedPrefixBytes",
          +[](const WebDemoTextConversionResult& res) -> uint32_t {
            return static_cast<uint32_t>(res.supported_prefix_bytes);
          });

  emscripten::class_<AlignedByteBuffer>("AlignedByteBuffer")
      .constructor<>()
      .function("reserve", &AlignedByteBuffer::Reserve)
      .function(
          "appendChunkPtr",
          +[](AlignedByteBuffer& buf, uintptr_t ptr, size_t len) -> bool {
            return buf.Append(
                reinterpret_cast<const uint8_t*>(ptr), len,
                StreamingXzDecompressor::kDefaultMaxDecompressedBytes);
          })
      .function("size", &AlignedByteBuffer::size);

  emscripten::class_<StreamingXzDecompressor>("StreamingXzDecompressor")
      .constructor<>()
      .function(
          "feedChunkPtr",
          +[](StreamingXzDecompressor& dec, uintptr_t ptr,
              size_t len) -> absl::Status {
            return dec.FeedChunk(
                absl::string_view(reinterpret_cast<const char*>(ptr), len));
          });

  emscripten::class_<TenjiWebDemoEngine>("TenjiWebDemoEngine")
      .constructor<>()
      .function(
          "loadMecariModelFromDecompressor",
          +[](TenjiWebDemoEngine& engine,
              StreamingXzDecompressor& dec) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadMecariModelFromDecompressor(dec);
          })
      .function(
          "loadMecariModelFromBuffer",
          +[](TenjiWebDemoEngine& engine,
              AlignedByteBuffer& buf) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadMecariModelFromBuffer(buf);
          })
      .function(
          "loadMecariModelBytesPtr",
          +[](TenjiWebDemoEngine& engine, uintptr_t ptr,
              size_t len) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadMecariModelBytes(
                absl::string_view(reinterpret_cast<const char*>(ptr), len));
          })
      .function(
          "loadWhitespaceModelFromDecompressor",
          +[](TenjiWebDemoEngine& engine,
              StreamingXzDecompressor& dec) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadWhitespaceModelFromDecompressor(dec);
          })
      .function(
          "loadWhitespaceModelFromBuffer",
          +[](TenjiWebDemoEngine& engine,
              AlignedByteBuffer& buf) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadWhitespaceModelFromBuffer(buf);
          })
      .function(
          "loadWhitespaceModelBytesPtr",
          +[](TenjiWebDemoEngine& engine, uintptr_t ptr,
              size_t len) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadWhitespaceModelBytes(
                absl::string_view(reinterpret_cast<const char*>(ptr), len));
          })
      .function(
          "loadPronAlignerFromBuffer",
          +[](TenjiWebDemoEngine& engine,
              AlignedByteBuffer& buf) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadPronAlignerFromBuffer(buf);
          })
      .function(
          "loadPronAlignerBytesPtr",
          +[](TenjiWebDemoEngine& engine, uintptr_t ptr,
              size_t len) -> absl::Status {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.LoadPronAlignerBytes(
                absl::string_view(reinterpret_cast<const char*>(ptr), len));
          })
      .function("hasMecariModel", &TenjiWebDemoEngine::HasMecariModel)
      .function("hasWhitespaceModel", &TenjiWebDemoEngine::HasWhitespaceModel)
      .function("hasPronAligner", &TenjiWebDemoEngine::HasPronAligner)
      .function("isJapaneseToTenjiReady",
                &TenjiWebDemoEngine::IsJapaneseToTenjiReady)
      .function(
          "convertJapaneseToTenji",
          +[](const TenjiWebDemoEngine& engine, const std::string& raw_input,
              bool fine_grained_alignment)
              -> absl::StatusOr<WebDemoJapaneseToTenjiResult> {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.ConvertJapaneseToTenji(raw_input,
                                                 fine_grained_alignment,
                                                 /*is_mcorpus=*/false);
          })
      .function(
          "convertJapaneseToTenji",
          +[](const TenjiWebDemoEngine& engine, const std::string& raw_input,
              bool fine_grained_alignment,
              bool is_mcorpus) -> absl::StatusOr<WebDemoJapaneseToTenjiResult> {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return engine.ConvertJapaneseToTenji(
                raw_input, fine_grained_alignment, is_mcorpus);
          })
      .class_function(
          "convertKanaToTenji",
          +[](const std::string& kana_input)
              -> absl::StatusOr<WebDemoTextConversionResult> {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return TenjiWebDemoEngine::ConvertKanaToTenji(kana_input);
          })
      .class_function(
          "convertTenjiToHiragana",
          +[](const std::string& tenji_input)
              -> absl::StatusOr<WebDemoTextConversionResult> {
            if (absl::Status s = EnsureIcuDataInitialized(); !s.ok()) {
              return s;
            }
            return TenjiWebDemoEngine::ConvertTenjiToHiragana(tenji_input);
          });
}
