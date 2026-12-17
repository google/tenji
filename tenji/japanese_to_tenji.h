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

#ifndef TENJI_JAPANESE_TO_TENJI_H_
#define TENJI_JAPANESE_TO_TENJI_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "absl/container/inlined_vector.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/special_prons.h"
#include "mecari/util.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "subako_nlp/unicode/unicode_string.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/kana_to_tenji.h"
#include "tenji/kanji_numerals.h"
#include "tenji/special_case_replacements.h"
#include "tenji/util.h"
#include "tenji/whitespace/candidates.h"
#include "tenji/whitespace/tenji_whitespace_model.h"
#include "unicode/edits.h"

namespace tenji {
namespace internal {
void HandleWhitespaceBeforeNode(bool should_insert_space,
                                absl::string_view leading_whitespace,
                                icu::Edits& mecari_edits, std::string& result);
void HandleWhitespaceBeforeSubNode(bool should_insert_space,
                                   const subako_nlp::UnicodeString& text,
                                   absl::Span<const uint32_t> subnode_begins,
                                   size_t subnode_index,
                                   icu::Edits& mecari_edits,
                                   std::string& result);
void UpdateEdits(
    absl::string_view input, absl::string_view output, icu::Edits& edits,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data);
absl::Status ApplyVerbEndingTeRewrite(std::string& result, icu::Edits* edits);

// Whether the surface of a node should be passed through without any
// modifications, e.g. Latin script and Numbers.
bool IsPassthroughSurface(absl::string_view surface);

void AppendUnalignedSubnode(
    absl::string_view surface, absl::string_view next_subnode_surface,
    absl::string_view pron, bool insert_space, std::string& result,
    icu::Edits& edits, absl::string_view& remaining_node_surface,
    size_t& unaligned_output_length,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data);
void AppendAlignedSubnode(
    absl::string_view surface, absl::string_view pron, std::string& result,
    icu::Edits& edits,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data);
}  // namespace internal

// Converts a Mecari path to kana suitable for passing into a Japanese braille
// system.
//
// Whitespace is currently inserted at pitch accent boundaries. This is not
// correct. This function can be improved in the future by adding POS
// information for better whitespace insertion.
//
// If `edits` is given, it will be updated to reflect the replacements
// made.
//
// If `pron_aligner_data` is given, it will be used to make the alignments
// in `edits` more fine-grained.
template <typename MecariNodeT>
absl::StatusOr<std::string> JapaneseToKanaForTenjiFromMecariPath(
    const subako_nlp::UnicodeString& text,
    absl::Span<const MecariNodeT* const> mecari_path,
    const TenjiWhitespaceModel<MecariNodeT>& whitespace_model,
    std::string* whitespace_model_diagnostics = nullptr,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data =
        nullptr,
    icu::Edits* edits = nullptr, absl::string_view trailing_whitespace = {}) {
  using ::tenji::internal::UpdateEdits;
  using MecariSubNodeT = typename MecariNodeT::value_type;

  icu::Edits mecari_edits;
  std::string result;
  std::vector<subako_nlp::MaxEntFeature> features_buf;
  const std::vector<KanjiNumeralSpan> kanji_numeral_spans =
      FindKanjiNumeralSpans<MecariNodeT>(text, mecari_path);

  const auto check_whitespace_insertion_candidate =
      [&](const subako_nlp::UnicodeString& span_text, size_t node_index,
          size_t subnode_index, size_t subnode_begin) -> absl::StatusOr<bool> {
    ABSL_ASSIGN_OR_RETURN(
        const bool is_candidate,
        IsWhitespaceInsertionCandidate(
            span_text, mecari_path, node_index, subnode_index, subnode_begin,
            absl::MakeConstSpan(kanji_numeral_spans)));
    if (!is_candidate) return false;
    std::string whitespace_diagnostics_buf;
    ABSL_ASSIGN_OR_RETURN(bool should_insert_space,
                          whitespace_model.ShouldInsertSpaceBeforeNode(
                              span_text, mecari_path, node_index, subnode_index,
                              subnode_begin, &features_buf,
                              whitespace_model_diagnostics == nullptr
                                  ? nullptr
                                  : &whitespace_diagnostics_buf,
                              absl::MakeConstSpan(kanji_numeral_spans)));
    if (whitespace_model_diagnostics != nullptr) {
      if (!whitespace_model_diagnostics->empty())
        *whitespace_model_diagnostics += '\n';
      const MecariNodeT& node = *mecari_path[node_index];
      if (should_insert_space) {
        absl::StrAppend(whitespace_model_diagnostics, "✔ Whitespace before [",
                        GetJapaneseSubNodeSpellingOrPron(
                            node, node.subnodes[subnode_index]),
                        "]:\n");
      } else {
        absl::StrAppend(whitespace_model_diagnostics,
                        "✘ No whitespace before [",
                        GetJapaneseSubNodeSpellingOrPron(
                            node, node.subnodes[subnode_index]),
                        "]:\n");
      }
      absl::StrAppend(whitespace_model_diagnostics, whitespace_diagnostics_buf);
    }
    return should_insert_space;
  };

  for (size_t node_index = 0; node_index < mecari_path.size(); ++node_index) {
    const MecariNodeT& node = *mecari_path[node_index];
    ABSL_ASSIGN_OR_RETURN(const bool should_insert_space,
                          check_whitespace_insertion_candidate(
                              text, node_index, /*subnode_index=*/0,
                              /*subnode_begin=*/node.surface_begin(text)));
    internal::HandleWhitespaceBeforeNode(should_insert_space,
                                         node.leading_whitespace(text),
                                         mecari_edits, result);
    if (const KanjiNumeralSpan* kanji_span =
            FindKanjiNumeralSpanStartingAt(kanji_numeral_spans, node_index);
        kanji_span != nullptr) {
      if (kanji_span->is_ichiban) {
        DCHECK_EQ(kanji_span->end_node, node_index + 1);
        constexpr absl::string_view kIchibanDigits = "1";
        constexpr absl::string_view kBanKana = "ばん";
        constexpr size_t kIchiSurfaceLen = absl::string_view("一").size();
        constexpr size_t kBanSurfaceLen = absl::string_view("番").size();
        DCHECK_EQ(node.surface().size(), kIchiSurfaceLen + kBanSurfaceLen);
        absl::StrAppend(&result, kIchibanDigits, kBanKana);
        mecari_edits.addReplace(kIchiSurfaceLen, kIchibanDigits.size());
        mecari_edits.addReplace(kBanSurfaceLen, kBanKana.size());
      } else {
        absl::StrAppend(&result, kanji_span->digits);
        size_t total_bytes = 0;
        size_t total_code_points = 0;
        for (size_t k = kanji_span->begin_node; k < kanji_span->end_node; ++k) {
          absl::string_view surf = mecari_path[k]->surface();
          total_bytes += surf.size();
          if (kanji_span->is_positional) {
            while (!surf.empty()) {
              subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&surf);
              ++total_code_points;
            }
          }
        }
        if (kanji_span->is_positional &&
            total_code_points == kanji_span->digits.size()) {
          // Positional digits: align each kanji digit 1:1 with its ASCII digit.
          for (size_t k = kanji_span->begin_node; k < kanji_span->end_node;
               ++k) {
            absl::string_view surf = mecari_path[k]->surface();
            while (!surf.empty()) {
              const size_t cp_len =
                  subako_nlp::FirstUtf8CodePointLen(surf.data());
              mecari_edits.addReplace(cp_len, 1);
              surf.remove_prefix(cp_len);
            }
          }
        } else {
          mecari_edits.addReplace(total_bytes, kanji_span->digits.size());
        }
      }
      node_index = kanji_span->end_node - 1;
      continue;
    }
    if (const absl::string_view special_case_replacement =
            internal::GetSpecialCaseReplacement(node.surface());
        !special_case_replacement.empty()) {
      absl::StrAppend(&result, special_case_replacement);
      mecari_edits.addReplace(node.surface().size(),
                              special_case_replacement.size());
    } else if (IsMinusSign(node)) {
      // `-` is written in a special way when representing a minus sign.
      constexpr absl::string_view kMinus = "⠔";
      absl::StrAppend(&result, kMinus);
      mecari_edits.addReplace(node.surface().size(), kMinus.size());
    } else if (internal::IsPassthroughSurface(node.surface()) ||
               // Pass through nodes with special prons, such as pauses and
               // empty prons.
               (node.subnodes.empty() ||
                (node.subnodes.size() == 1 &&
                 mecari::IsSpecialPron(node.subnodes[0].pron())))) {
      absl::StrAppend(&result, node.surface());
      mecari_edits.addUnchanged(node.surface().size());
    } else {
      ABSL_ASSIGN_OR_RETURN(
          (absl::InlinedVector<uint32_t, 8> subnode_begins),
          whitespace_internal::GetSubnodeTextOffsets(text, node));
      if (subnode_begins.empty()) {
        // No alignment between subnodes and the node's surface,
        // so we will use concatenated node spellings as text without context
        // for whitespace model feature extraction.
        std::string concatenated_spellings_str;
        subnode_begins.push_back(0);
        for (const auto& subnode : node.subnodes) {
          const absl::string_view subnode_spelling =
              GetJapaneseSubNodeSpellingOrPron(node, subnode);
          absl::StrAppend(&concatenated_spellings_str, subnode_spelling);
          ABSL_ASSIGN_OR_RETURN(const size_t subnode_spelling_len,
                                subako_nlp::Utf8StrLen(subnode_spelling));
          subnode_begins.push_back(subnode_begins.back() +
                                   subnode_spelling_len);
        }

        absl::string_view remaining_unaligned_surface = node.surface();
        size_t unaligned_output_length = 0;
        ABSL_ASSIGN_OR_RETURN(
            subako_nlp::UnicodeString concatenated_spellings,
            subako_nlp::UnicodeString::FromUTF8(concatenated_spellings_str));
        internal::AppendUnalignedSubnode(
            /*surface=*/GetJapaneseSubNodeSpellingOrPron(node,
                                                         node.subnodes[0]),
            /*next_subnode_surface=*/node.subnodes.size() == 1
                ? absl::string_view()
                : GetJapaneseSubNodeSpellingOrPron(node, node.subnodes[1]),
            node.subnodes[0].pron(), /*insert_space=*/false, result,
            mecari_edits, remaining_unaligned_surface, unaligned_output_length,
            pron_aligner_data);
        for (size_t subnode_index = 1; subnode_index < node.subnodes.size();
             ++subnode_index) {
          ABSL_ASSIGN_OR_RETURN(
              const bool should_insert_space,
              check_whitespace_insertion_candidate(
                  concatenated_spellings, node_index, subnode_index,
                  subnode_begins[subnode_index]));
          internal::AppendUnalignedSubnode(
              /*surface=*/GetJapaneseSubNodeSpellingOrPron(
                  node, node.subnodes[subnode_index]),
              /*next_subnode_surface=*/node.subnodes.size() == subnode_index + 1
                  ? absl::string_view()
                  : GetJapaneseSubNodeSpellingOrPron(
                        node, node.subnodes[subnode_index + 1]),
              node.subnodes[subnode_index].pron(), should_insert_space, result,
              mecari_edits, remaining_unaligned_surface,
              unaligned_output_length, pron_aligner_data);
        }
        if (unaligned_output_length > 0) {
          UpdateEdits(remaining_unaligned_surface,
                      absl::string_view(result).substr(result.size() -
                                                       unaligned_output_length),
                      mecari_edits, pron_aligner_data);
        }
        continue;
      }

      // We have an alignment between subnodes and the node's surface
      // and will consider inserting spaces between subnodes.
      for (size_t subnode_index = 0; subnode_index < node.subnodes.size();
           ++subnode_index) {
        const MecariSubNodeT& subnode = node.subnodes[subnode_index];
        if (subnode_index != 0) {
          ABSL_ASSIGN_OR_RETURN(const bool should_insert_space,
                                check_whitespace_insertion_candidate(
                                    text, node_index, subnode_index,
                                    subnode_begins[subnode_index]));
          internal::HandleWhitespaceBeforeSubNode(should_insert_space, text,
                                                  subnode_begins, subnode_index,
                                                  mecari_edits, result);
        }
        internal::AppendAlignedSubnode(
            /*surface=*/text.utf8_slice(subnode_begins[subnode_index],
                                        subnode_begins[subnode_index + 1]),
            subnode.pron(), result, mecari_edits, pron_aligner_data);
      }
    }
  }

  ABSL_RETURN_IF_ERROR(internal::ApplyVerbEndingTeRewrite(
      result, edits != nullptr ? &mecari_edits : nullptr));

  if (!trailing_whitespace.empty()) {
    absl::StrAppend(&result, trailing_whitespace);
    mecari_edits.addUnchanged(trailing_whitespace.size());
  }

  if (edits != nullptr) {
    ABSL_ASSIGN_OR_RETURN(*edits,
                          subako_nlp::ComposeEdits(*edits, mecari_edits));
  }
  return result;
}

// Normalizes the input to the Mecari Tenji model.
// If `edits` is given, it will be updated to reflect the replacements
// made.
absl::StatusOr<std::string> NormalizeInput(absl::string_view input,
                                           icu::Edits* edits);

// Converts Japanese to kana that can be passed to the `KanaToTenji` function.
// If `edits` is given, it will be updated to reflect the replacements
// made.
template <typename MecariAnalyzerT>
absl::StatusOr<std::string> JapaneseToKanaForTenjiFromMecariAnalyzer(
    absl::string_view input, const MecariAnalyzerT& mecari_analyzer,
    const TenjiWhitespaceModel<
        typename MecariAnalyzerT::lattice_type::value_type>& whitespace_model,
    std::string* whitespace_model_diagnostics = nullptr,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data =
        nullptr,
    icu::Edits* edits = nullptr) {
  using MecariLatticeT = typename MecariAnalyzerT::lattice_type;
  using MecariNodeT = typename MecariLatticeT::value_type;

  ABSL_ASSIGN_OR_RETURN(std::string normalized_input,
                        NormalizeInput(input, edits));

  // Mecari does not support trailing whitespace, so we strip it here
  // and reattach it later in `JapaneseToKanaForTenjiFromMecariPath`.
  absl::string_view trimmed_input =
      mecari_util::StripTrailingWhitespace(normalized_input);

  MecariLatticeT mecari_lattice;
  ABSL_ASSIGN_OR_RETURN(auto mecari_path,
                        mecari_analyzer.Analyze(trimmed_input, &mecari_lattice,
                                                /*diagnostics=*/nullptr));
  ABSL_RETURN_IF_ERROR(mecari_analyzer.PredictAccents(&mecari_lattice,
                                                      mecari_path,
                                                      /*diagnostics=*/nullptr));

  ABSL_ASSIGN_OR_RETURN(
      std::string result,
      JapaneseToKanaForTenjiFromMecariPath<MecariNodeT>(
          mecari_lattice.text(),
          absl::Span<const MecariNodeT* const>(mecari_path), whitespace_model,
          whitespace_model_diagnostics, pron_aligner_data, edits,
          normalized_input.substr(trimmed_input.size())));

  return result;
}

// Converts Japanese to Tenji (Japanese Braille).
// If `edits` is given, it will be updated to reflect the replacements
// made.
template <typename MecariAnalyzerT>
absl::StatusOr<std::string> JapaneseToTenjiFromMecariAnalyzer(
    absl::string_view input, const MecariAnalyzerT& mecari_analyzer,
    const TenjiWhitespaceModel<
        typename MecariAnalyzerT::lattice_type::value_type>& whitespace_model,
    std::string* whitespace_model_diagnostics = nullptr,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data =
        nullptr,
    icu::Edits* edits = nullptr) {
  ABSL_ASSIGN_OR_RETURN(
      std::string kana,
      JapaneseToKanaForTenjiFromMecariAnalyzer(
          input, mecari_analyzer, whitespace_model,
          whitespace_model_diagnostics, pron_aligner_data, edits));
  return KanaToTenji(kana, edits);
}

}  // namespace tenji

#endif  // TENJI_JAPANESE_TO_TENJI_H_
