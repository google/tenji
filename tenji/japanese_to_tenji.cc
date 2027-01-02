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

#include "tenji/japanese_to_tenji.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "mecari/input_normalization.h"
#include "mecari/pron_converter/pron_aligner.h"
#include "mecari/pron_converter/pron_aligner_data.h"
#include "mecari/pron_converter/pron_exceptions.h"
#include "mecari/special_prons.h"
#include "re2/re2.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "subako_nlp/unicode/unicode_string.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/kana_to_tenji.h"
#include "tenji/util.h"
#include "unicode/edits.h"

namespace tenji {

namespace {

bool IsHiragana(absl::string_view text) {
  while (!text.empty()) {
    const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&text);
    if (cp < U'ぁ' || cp > U'ゖ') return false;
  }
  return true;
}

}  // namespace

absl::StatusOr<std::string> NormalizeInput(absl::string_view input,
                                           icu::Edits* edits) {
  return mecari::NormalizeAndRewrite({.for_braille = true}, input, edits);
}

namespace internal {

void HandleWhitespaceBeforeNode(bool should_insert_space,
                                absl::string_view leading_whitespace,
                                icu::Edits& mecari_edits, std::string& result) {
  if (!leading_whitespace.empty()) {
    absl::StrAppend(&result, leading_whitespace);
    mecari_edits.addUnchanged(leading_whitespace.size());
  } else if (should_insert_space) {
    result += ' ';
    mecari_edits.addReplace(0, 1);
  }
}

void HandleWhitespaceBeforeSubNode(bool should_insert_space,
                                   const subako_nlp::UnicodeString& text,
                                   absl::Span<const uint32_t> subnode_begins,
                                   size_t subnode_index,
                                   icu::Edits& mecari_edits,
                                   std::string& result) {
  size_t leading_whitespace = 0;
  while (subnode_begins[subnode_index] - leading_whitespace >= 1 &&
         text.code_point(subnode_begins[subnode_index] - leading_whitespace -
                         1) == U' ') {
    ++leading_whitespace;
  }
  if (leading_whitespace != 0) {
    result += ' ';
    if (leading_whitespace == 1) {
      mecari_edits.addUnchanged(1);
    } else {
      mecari_edits.addReplace(leading_whitespace, 1);
    }
  } else if (should_insert_space) {
    result += ' ';
    mecari_edits.addReplace(0, 1);
  }
}

bool IsPassthroughSurface(absl::string_view surface) {
  while (!surface.empty()) {
    size_t prefix_size = KanaToTenjiSupportedPrefixLen(surface);
    if (prefix_size == 0) return false;
    if (IsHiragana(surface.substr(0, prefix_size))) {
      // Hiragana pronunciation may be different from the written form,
      // e.g. こんにちは, so we do not pass through Hiragana.
      return false;
    }
    surface.remove_prefix(prefix_size);
  }
  return true;
}

void AppendUnalignedSubnode(
    absl::string_view surface, absl::string_view next_subnode_surface,
    absl::string_view pron, bool insert_space, std::string& result,
    icu::Edits& edits, absl::string_view& remaining_node_surface,
    size_t& unaligned_output_length,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data) {
  if (unaligned_output_length == 0 &&
      absl::StartsWith(remaining_node_surface, surface)) {
    if (insert_space) {
      result += ' ';
      edits.addReplace(0, 1);
    }
    AppendAlignedSubnode(surface, pron, result, edits, pron_aligner_data);
    remaining_node_surface.remove_prefix(surface.size());
  } else if (unaligned_output_length == 0 && !remaining_node_surface.empty() &&
             next_subnode_surface == remaining_node_surface) {
    // Special case: single subnode insertion (e.g. archaic "の")
    // 石龍比売命 → いわたつひめの みこと
    if (insert_space) {
      result += ' ';
      edits.addReplace(0, 1);
    }
    absl::StrAppend(&result, pron);
    edits.addReplace(0, pron.size());
  } else {
    if (insert_space) {
      result += ' ';
      ++unaligned_output_length;
    }
    if (!surface.empty() && internal::IsPassthroughSurface(surface)) {
      absl::StrAppend(&result, surface);
      unaligned_output_length += surface.size();
    } else if (!mecari::IsSpecialPron(pron)) {
      absl::StrAppend(&result, pron);
      unaligned_output_length += pron.size();
    }
  }
}

void AppendAlignedSubnode(
    absl::string_view surface, absl::string_view pron, std::string& result,
    icu::Edits& edits,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data) {
  if (!surface.empty() && IsPassthroughSurface(surface)) {
    absl::StrAppend(&result, surface);
    edits.addUnchanged(surface.size());
  } else if (pron.empty()) {
    edits.addReplace(surface.size(), 0);
  } else {
    absl::StrAppend(&result, pron);
    UpdateEdits(surface, pron, edits, pron_aligner_data);
  }
}

void UpdateEdits(
    absl::string_view input, absl::string_view output, icu::Edits& edits,
    const mecari::japanese_pron_aligner::PronAlignerData* pron_aligner_data) {
  const absl::string_view common_prefix =
      FindLongestCommonPrefixUtf8(input, output);
  const absl::string_view common_suffix = FindLongestCommonSuffixUtf8(
      input.substr(common_prefix.size()), output.substr(common_prefix.size()));

  if (!common_prefix.empty()) {
    edits.addUnchanged(common_prefix.size());
    input.remove_prefix(common_prefix.size());
    output.remove_prefix(common_prefix.size());
  }
  if (pron_aligner_data != nullptr) {
    const absl::string_view mid_input =
        input.substr(0, input.size() - common_suffix.size());
    const absl::string_view mid_output =
        output.substr(0, output.size() - common_suffix.size());
    mecari::japanese_pron_aligner::PronAlignment alignment =
        mecari::japanese_pron_aligner::GetPronAlignment(mid_input, mid_output,
                                                        *pron_aligner_data);

    std::vector<size_t> orig_pron_sizes;
    orig_pron_sizes.reserve(alignment.size());
    for (const auto& [surface, pron] : alignment) {
      orig_pron_sizes.push_back(pron.size());
    }
    std::vector<bool> keep_as_is;
    // Alignment doesn't work well for jukujikun, so we apply some exceptions.
    // Keep original `output` byte lengths because `output` itself is not
    // rewritten here and fuzzy matches can change code-point length.
    mecari::japanese_pron_converter::RewriteAlignmentWithExceptions(
        &alignment, &keep_as_is,
        mecari::japanese_pron_converter::PronExceptionMode::kForTenji);

    CHECK_EQ(alignment.size(), orig_pron_sizes.size());
    CHECK_EQ(keep_as_is.size(), alignment.size());
    size_t output_offset = 0;
    for (size_t i = 0; i < alignment.size();) {
      size_t pron_size = orig_pron_sizes[i];
      size_t j = i + 1;
      if (keep_as_is[i]) {
        while (j < alignment.size() && keep_as_is[j] &&
               alignment[j].first.empty() && alignment[j].second.empty()) {
          pron_size += orig_pron_sizes[j];
          ++j;
        }
      }
      const absl::string_view surface = alignment[i].first;
      if (surface == mid_output.substr(output_offset, pron_size)) {
        edits.addUnchanged(surface.size());
      } else {
        edits.addReplace(surface.size(), pron_size);
      }
      output_offset += pron_size;
      i = j;
    }
  } else {
    edits.addReplace(input.size() - common_suffix.size(),
                     output.size() - common_suffix.size());
  }
  if (!common_suffix.empty()) {
    edits.addUnchanged(common_suffix.size());
  }
}

absl::Status ApplyVerbEndingTeRewrite(std::string& result, icu::Edits* edits) {
  // Verb forms like 思うて should be written as おもーて.
  // Mecari cannot handle this because it does not have access to the
  // POS information.
  //
  // However, we can assume that all -おうて without spaces are such verbs.
  // Otherwise, there would be a space between the two parts.
  static LazyRE2 kVerbEndingTe = {
      "([うくすつぬふむゆるゔぐずづぶぷぅゅおこそとのほもよろをごぞどぼぽぉょ])"
      "(う)(て)"};
  constexpr absl::string_view kChoonpu = "ー";
  absl::string_view result_view = result;
  icu::Edits replacement_edits;
  size_t last_end = 0;
  absl::string_view prefix, u, suffix;
  while (
      RE2::FindAndConsume(&result_view, *kVerbEndingTe, &prefix, &u, &suffix)) {
    const size_t match_end = result.size() - result_view.size();
    const size_t match_begin =
        match_end - (prefix.size() + u.size() + suffix.size());
    result.replace(match_begin + prefix.size(), u.size(), kChoonpu);
    if (edits != nullptr) {
      replacement_edits.addUnchanged(match_begin - last_end + prefix.size());
      replacement_edits.addReplace(u.size(), kChoonpu.size());
      replacement_edits.addUnchanged(suffix.size());
    }
    last_end = match_end;
  }
  if (edits != nullptr) {
    if (last_end < result.size()) {
      replacement_edits.addUnchanged(result.size() - last_end);
    }

    ABSL_ASSIGN_OR_RETURN(*edits,
                          subako_nlp::ComposeEdits(*edits, replacement_edits));
  }
  return absl::OkStatus();
}

}  // namespace internal
}  // namespace tenji
