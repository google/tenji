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
#include <string>
#include <utility>
#include <vector>

#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/strings/string_view.h"
#include "flatbuffers/buffer.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "flatbuffers/vector.h"
#include "flatbuffers/verifier.h"
#include "gloop/base/init_google.h"
#include "gloop/util/status/ret_check.h"
#include "mecari/filesystem.h"
#include "subako_nlp/hamlex/builder/list_offsets_builder.h"
#include "subako_nlp/hamlex/builder/trie_builder.h"
#include "tenji/tenji_data.lite.fbs.h"
#include "tenji/tenji_tsv_reader.h"

ABSL_FLAG(std::string, input, "", "TSV with tenji mappings");
ABSL_FLAG(std::string, output, "", "Output binary file");

namespace tenji {
namespace {

absl::Status BuildTenjiData(absl::string_view input_path,
                            absl::string_view output_path) {
  ABSL_ASSIGN_OR_RETURN(const std::vector<TsvEntry> entries,
                        ReadTenjiTsv(input_path));
  subako_nlp::hamlex::TrieBuilder key_trie_builder;
  std::vector<std::vector<uint8_t>> values;
  for (const auto& [key, value, flags] : entries) {
    key_trie_builder.Add(key);
    // The value (a sequence of Braille symbols) represented as numbers from
    // 0 to 63.
    std::vector<uint8_t>& val_out = values.emplace_back();
    // The remaining value to encode.
    absl::string_view val_in = value;
    while (!val_in.empty()) {
      // Only Braille code points are allowed ("⠀" U+2800 to "⠿" U+283F).
      if (val_in.size() < 3 || val_in[0] != '\xE2' || val_in[1] != '\xA0' ||
          static_cast<unsigned char>(val_in[2]) < 128 ||
          static_cast<unsigned char>(val_in[2]) > 191) {
        return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
               << "The value for [" << key
               << "] contains non-Braille code points [" << value << "]";
      }
      val_out.push_back(val_in[2] - 128);
      val_in.remove_prefix(3);
    }
  }
  subako_nlp::hamlex::TrieBuilderResult key_trie_builder_result =
      std::move(key_trie_builder).Build();

  // Re-order the values according to the constructed trie IDs.
  std::vector<std::vector<uint8_t>> values_reordered;
  values_reordered.resize(values.size());
  std::vector<uint16_t> flags_reordered;
  flags_reordered.resize(values.size());
  for (size_t i = 0; i < key_trie_builder_result.size(); ++i) {
    const auto target_index = key_trie_builder_result.id(i);
    values_reordered[target_index] = std::move(values[i]);
    flags_reordered[target_index] = entries[i].flags;
  }
  std::vector<uint64_t> offsets;
  offsets.reserve(values_reordered.size() + 1);
  uint64_t offset = 0;
  std::vector<uint8_t> values_data;
  for (const std::vector<uint8_t>& val : values_reordered) {
    offsets.push_back(offset);
    offset += val.size();
    for (uint8_t v : val) values_data.push_back(v);
  }
  offsets.push_back(offset);
  const subako_nlp::hamlex::ListOffsetsBuilderResult list_offsets =
      subako_nlp::hamlex::BuildListOffsets(offsets);

  flatbuffers::FlatBufferBuilder fbb;
  const flatbuffers::Offset<flatbuffers::Vector<uint8_t>> values_data_fb =
      fbb.CreateVector(reinterpret_cast<const uint8_t*>(values_data.data()),
                       values_data.size());

  const flatbuffers::Offset<flatbuffers::Vector<uint8_t>> trie_data_fb =
      key_trie_builder_result.ToFlatBuffer(fbb);

  const flatbuffers::Offset<flatbuffers::Vector<uint16_t>> flags_data_fb =
      fbb.CreateVector(
          reinterpret_cast<const uint16_t*>(flags_reordered.data()),
          flags_reordered.size());

  FinishTenjiDataFbBuffer(
      fbb, CreateTenjiDataFb(fbb, trie_data_fb, values_data_fb,
                             list_offsets.ToFlatBuffer(fbb), flags_data_fb));
  flatbuffers::Verifier verifier(fbb.GetBufferPointer(), fbb.GetSize());
  RET_QCHECK(verifier.VerifyBuffer<TenjiDataFb>());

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
  CHECK_OK(tenji::BuildTenjiData(input_path, output_path));
  return 0;
}
