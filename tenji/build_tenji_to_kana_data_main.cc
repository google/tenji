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

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "gloop/base/init_google.h"
#include "mecari/filesystem.h"
#include "subako_nlp/hamlex/builder/list_offsets_builder.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/tenji_data.h"
#include "tenji/tenji_to_kana_data.lite.fbs.h"
#include "tenji/tenji_tsv_reader.h"

ABSL_FLAG(std::string, input, "", "TSV with tenji mappings");
ABSL_FLAG(std::string, output, "", "Output binary file");

namespace tenji {
namespace {

bool IsHiraganaChar(char32_t cp) {
  // Hiragana block (U+3041–U+3096), plus the katakana-hiragana prolonged sound
  // mark ー (U+30FC) which is used in kana text alongside hiragana.
  return (cp >= U'ぁ' && cp <= U'ゖ') || cp == U'ー';
}

bool IsHiragana(absl::string_view text) {
  if (text.empty()) return false;
  while (!text.empty()) {
    const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&text);
    if (!IsHiraganaChar(cp)) return false;
  }
  return true;
}

bool IsJapanesePunctuationChar(char32_t cp) {
  return (cp >= 0x3001 && cp <= 0x303f);
}

bool IsJapanesePunctuation(absl::string_view text) {
  if (text.empty()) return false;
  while (!text.empty()) {
    const char32_t cp = subako_nlp::UnsafeConsumeFirstUtf8CodePoint(&text);
    if (!IsJapanesePunctuationChar(cp)) return false;
  }
  return true;
}

struct TrieDataOffsets {
  flatbuffers::Offset<flatbuffers::Vector<uint8_t>> trie;
  flatbuffers::Offset<flatbuffers::Vector<uint8_t>> values;
  flatbuffers::Offset<flatbuffers::Vector<uint8_t>> offsets;
};

TrieDataOffsets BuildTrie(flatbuffers::FlatBufferBuilder& fbb,
                          const std::map<std::string, std::string>& mapping) {
  subako_nlp::hamlex::TrieBuilder trie_builder;
  std::vector<std::string> values_list;
  for (const auto& [braille, text] : mapping) {
    trie_builder.Add(braille);
    values_list.push_back(text);
  }
  subako_nlp::hamlex::TrieBuilderResult trie_result =
      std::move(trie_builder).Build();

  std::vector<std::string> values_reordered;
  values_reordered.resize(values_list.size());
  for (size_t i = 0; i < trie_result.size(); ++i) {
    values_reordered[trie_result.id(i)] = std::move(values_list[i]);
  }

  std::vector<uint64_t> offsets_list;
  offsets_list.reserve(values_reordered.size() + 1);
  uint64_t offset = 0;
  std::vector<uint8_t> values_data;
  for (const std::string& val : values_reordered) {
    offsets_list.push_back(offset);
    offset += val.size();
    for (char c : val) values_data.push_back(static_cast<uint8_t>(c));
  }
  offsets_list.push_back(offset);
  const subako_nlp::hamlex::ListOffsetsBuilderResult list_offsets =
      subako_nlp::hamlex::BuildListOffsets(offsets_list);

  return {
      trie_result.ToFlatBuffer(fbb),
      fbb.CreateVector(values_data),
      list_offsets.ToFlatBuffer(fbb),
  };
}

absl::Status BuildTenjiToKanaData(absl::string_view input_path,
                                  absl::string_view output_path) {
  ABSL_ASSIGN_OR_RETURN(const std::vector<TsvEntry> entries,
                        ReadTenjiTsv(input_path));

  auto update_mapping = [](std::map<std::string, std::string>& mapping,
                           const std::string& braille, absl::string_view text) {
    auto it = mapping.find(braille);
    if (it == mapping.end()) {
      mapping[braille] = text;
    } else {
      // Prefer Hiragana.
      if (IsHiragana(text) && !IsHiragana(it->second)) {
        mapping[braille] = text;
        return;
      }
      if (IsHiragana(it->second) && !IsHiragana(text)) {
        return;
      }
      // Prefer Japanese punctuation.
      if (IsJapanesePunctuation(text) && !IsJapanesePunctuation(it->second)) {
        mapping[braille] = text;
      }
    }
  };

  std::map<std::string, std::string> japanese_mapping;
  std::map<std::string, std::string> number_mapping;
  std::map<std::string, std::string> latin_mapping;

  for (const auto& entry : entries) {
    if (entry.braille.empty()) continue;
    // Japanese context. Skip entries whose braille key in Japanese context
    // includes trailing spaces (e.g. ⠲ for '.') — those are only valid in
    // Latin context; in Japanese context the full sequence (e.g. ⠲⠀⠀ → 。)
    // is used instead.
    if (!(entry.flags & BrailleValue::kLatinContextOnly) &&
        !(entry.flags & BrailleValue::kTwoSpacesAfterInJapaneseContext)) {
      update_mapping(japanese_mapping, entry.braille, entry.text);
    }
    // Number context. Exclude superscript/subscript digits — they share Braille
    // codes with kana (e.g. ⠩ = く = ³) and are not part of regular number
    // sequences introduced by ⠼.
    if ((entry.flags & BrailleValue::kDigit) &&
        !(entry.flags & BrailleValue::kSuperscript) &&
        !(entry.flags & BrailleValue::kSubscript)) {
      update_mapping(number_mapping, entry.braille, entry.text);
    }
    // Latin context.
    if (entry.flags &
        (BrailleValue::kLatin | BrailleValue::kAllowedInLatinSpan |
         BrailleValue::kAllowedInLatinWord | BrailleValue::kLatinContextOnly)) {
      update_mapping(latin_mapping, entry.braille, entry.text);
    }
  }
  // In Japanese Braille, ⠲ (U+2832) represents 。 (Japanese full stop).
  // The TSV encodes it as ⠲⠀⠀ (with mandatory trailing spaces) for the
  // forward direction, but when decoding, ⠲ alone should also produce 。.
  // The longer key ⠲⠀⠀ → 。 is already in the trie (from the 。 TSV entry)
  // and will be preferred by longest-match when the spaces are present.
  japanese_mapping["\u2832"] = "\u3002";  // ⠲ → 。

  // Add specific entries for Number context if missing.
  if (number_mapping.find("\u2802") == number_mapping.end())
    number_mapping["\u2802"] = ".";  // decimal dot
  if (number_mapping.find("\u2804") == number_mapping.end())
    number_mapping["\u2804"] = ",";  // number comma
  // ⠤ (U+2824) is used as a hyphen between number groups in Japanese Braille
  // (e.g. ⠼⠉⠤⠼⠃⠁⠤⠼⠉ → 3-21-3). It has no kDigit flag so it would otherwise
  // fall back to the Japanese trie, which maps ⠤ to 「.
  if (number_mapping.find("\u2824") == number_mapping.end())
    number_mapping["\u2824"] = "-";  // hyphen between number groups

  flatbuffers::FlatBufferBuilder fbb;
  auto japanese = BuildTrie(fbb, japanese_mapping);
  auto number = BuildTrie(fbb, number_mapping);
  auto latin = BuildTrie(fbb, latin_mapping);

  auto data_fb = CreateTenjiToKanaDataFb(
      fbb, japanese.trie, japanese.values, japanese.offsets, number.trie,
      number.values, number.offsets, latin.trie, latin.values, latin.offsets);

  fbb.Finish(data_fb, "TNJK");

  return mecari::filesystem::SetContents(
      output_path,
      absl::string_view(reinterpret_cast<const char*>(fbb.GetBufferPointer()),
                        fbb.GetSize()),
      /*is_binary=*/true);
}

}  // namespace
}  // namespace tenji

int main(int argc, char* argv[]) {
  InitGoogle(argv[0], &argc, &argv, /*remove_flags=*/true);
  std::string input_path = absl::GetFlag(FLAGS_input);
  QCHECK(!input_path.empty()) << "--input is required";
  std::string output_path = absl::GetFlag(FLAGS_output);
  QCHECK(!output_path.empty()) << "--output is required";
  CHECK_OK(tenji::BuildTenjiToKanaData(input_path, output_path));
  return 0;
}
