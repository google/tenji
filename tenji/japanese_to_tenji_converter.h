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

#ifndef TENJI_JAPANESE_TO_TENJI_CONVERTER_H_
#define TENJI_JAPANESE_TO_TENJI_CONVERTER_H_

#include <optional>
#include <string>
#include <utility>

#include "absl/base/attributes.h"
#include "absl/base/nullability.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_converter/pron_aligner_data.lite.fbs.h"
#include "tenji/japanese_to_tenji.h"
#include "tenji/tenji_mecari_analyzer.h"
#include "tenji/whitespace/tenji_whitespace_model.h"
#include "tenji/whitespace/tenji_whitespace_model_data.lite.fbs.h"
#include "unicode/edits.h"

namespace tenji {

// Converts Japanese text to Japanese Braille (aka Tenji, 点字).
//
// This class is thread-compatible.
template <typename MecariAnalyzerT = tenji::MecariAnalyzer>
class JapaneseToTenjiConverter {
 public:
  using MecariNodeT = typename MecariAnalyzerT::lattice_type::value_type;

  // Creates a JapaneseToTenjiConverter.
  //
  // If `pron_aligner_data_flatbuffer` is given, it will be used to make the
  // alignments in `edits` more fine-grained.
  static absl::StatusOr<JapaneseToTenjiConverter> Create(
      const void* absl_nonnull mecari_flatbuffer ABSL_ATTRIBUTE_LIFETIME_BOUND,
      const void* absl_nonnull tenji_whitespace_flatbuffer
          ABSL_ATTRIBUTE_LIFETIME_BOUND,
      const void* pron_aligner_data_flatbuffer ABSL_ATTRIBUTE_LIFETIME_BOUND =
          nullptr) {
    using MecariOwnedResourcesT =
        typename MecariAnalyzerT::owned_resources_type;
    ABSL_RETURN_IF_ERROR(
        MecariOwnedResourcesT::CheckIdentifier(mecari_flatbuffer));
    std::optional<mecari::japanese_pron_aligner::PronAlignerData>
        pron_aligner_data;
    if (pron_aligner_data_flatbuffer != nullptr) {
      pron_aligner_data.emplace(
          flatbuffers::GetRoot<
              mecari::japanese_pron_aligner::PronAlignerDataFbs>(
              pron_aligner_data_flatbuffer));
    }
    return Create(
        *flatbuffers::GetRoot<typename MecariOwnedResourcesT::flatbuffer_type>(
            mecari_flatbuffer),
        *GetTenjiWhitespaceModelDataFb(tenji_whitespace_flatbuffer),
        std::move(pron_aligner_data));
  }

  static absl::StatusOr<JapaneseToTenjiConverter> Create(
      const typename MecariAnalyzerT::owned_resources_type::flatbuffer_type&
          mecari_flatbuffer,
      const TenjiWhitespaceModelDataFb& tenji_whitespace_flatbuffer,
      std::optional<mecari::japanese_pron_aligner::PronAlignerData>&&
          pron_aligner_data) {
    using MecariOwnedResourcesT =
        typename MecariAnalyzerT::owned_resources_type;
    ABSL_ASSIGN_OR_RETURN(auto mecari_resources,
                          MecariOwnedResourcesT::Build(&mecari_flatbuffer));
    ABSL_ASSIGN_OR_RETURN(
        auto whitespace_model,
        TenjiWhitespaceModel<MecariNodeT>::Create(tenji_whitespace_flatbuffer));
    return JapaneseToTenjiConverter(
        MecariAnalyzerT(std::move(mecari_resources)),
        std::move(whitespace_model), std::move(pron_aligner_data));
  }

  JapaneseToTenjiConverter(
      MecariAnalyzerT&& mecari_analyzer,
      TenjiWhitespaceModel<MecariNodeT>&& whitespace_model,
      std::optional<mecari::japanese_pron_aligner::PronAlignerData>&&
          pron_aligner_data)
      : mecari_analyzer_(std::move(mecari_analyzer)),
        whitespace_model_(std::move(whitespace_model)),
        pron_aligner_data_(std::move(pron_aligner_data)) {}

  // Converts Japanese text to a form that can be passed to the `KanaToTenji`
  // function. If `edits` is given, it will be updated to reflect the
  // replacements made.
  //
  // If this is the first steps in your pipeline, you must initialize the
  // `edits` with the size of the input, i.e.:
  //
  //   icu::Edits edits;
  //   edits.addUnchanged(input.size());
  //   ABSL_ASSIGN_OR_RETURN(std::string kana,
  //                    converter.ToKanaForTenji(input, &edits));
  //
  // Example:
  //
  //   // "東京の23区" → "とーきょーの 23く"
  //   ABSL_ASSIGN_OR_RETURN(std::string kana,
  //                     converter.ToKanaForTenji("東京の23区"));
  absl::StatusOr<std::string> ToKanaForTenji(
      absl::string_view input, icu::Edits* edits = nullptr,
      std::string* whitespace_model_diagnostics = nullptr) const {
    return JapaneseToKanaForTenjiFromMecariAnalyzer(
        input, mecari_analyzer_, whitespace_model_,
        whitespace_model_diagnostics,
        pron_aligner_data_.has_value() ? &*pron_aligner_data_ : nullptr, edits);
  }

  // Converts Japanese text to Japanese Braille (aka Tenji).
  //
  // If `edits` is given, it will be updated to reflect the
  // replacements made.
  //
  // If this is the first steps in your pipeline, you must initialize the
  // `edits` with the size of the input, i.e.:
  //
  //   icu::Edits edits;
  //   edits.addUnchanged(input.size());
  //   ABSL_ASSIGN_OR_RETURN(std::string tenji,
  //                    converter.ToTenji(input, &edits));
  //
  // Example:
  //
  //   // "東京の23区" → "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩"
  //   ABSL_ASSIGN_OR_RETURN(std::string tenji,
  //                    converter.ToTenji("東京の23区"));
  absl::StatusOr<std::string> ToTenji(
      absl::string_view input, icu::Edits* edits = nullptr,
      std::string* whitespace_model_diagnostics = nullptr) const {
    return JapaneseToTenjiFromMecariAnalyzer(
        input, mecari_analyzer_, whitespace_model_,
        whitespace_model_diagnostics,
        pron_aligner_data_.has_value() ? &*pron_aligner_data_ : nullptr, edits);
  }

 private:
  MecariAnalyzerT mecari_analyzer_;
  TenjiWhitespaceModel<MecariNodeT> whitespace_model_;
  std::optional<mecari::japanese_pron_aligner::PronAlignerData>
      pron_aligner_data_;
};

}  // namespace tenji

#endif  // TENJI_JAPANESE_TO_TENJI_CONVERTER_H_
