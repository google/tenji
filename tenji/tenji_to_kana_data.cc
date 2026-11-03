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

#include "tenji/tenji_to_kana_data.h"

#include <cstdint>
#include <utility>

#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "flatbuffers/vector.h"
#include "gloop/util/status/ret_check.h"
#include "subako_nlp/hamlex/list_offsets.h"
#include "subako_nlp/hamlex/trie.h"
#include "tenji/tenji_to_kana_data.lite.fbs.h"

namespace tenji {

absl::StatusOr<TenjiToKanaData> TenjiToKanaData::Create(
    const TenjiToKanaDataFb* data) {
  RET_QCHECK(data != nullptr);
  auto create_trie_map =
      [](const flatbuffers::Vector<uint8_t>* trie_data,
         const flatbuffers::Vector<uint8_t>* values_data,
         const flatbuffers::Vector<uint8_t>* list_offsets_data)
      -> absl::StatusOr<TenjiToKanaData::TrieMap> {
    RET_QCHECK(trie_data != nullptr);
    RET_QCHECK(values_data != nullptr);
    RET_QCHECK(list_offsets_data != nullptr);
    ABSL_ASSIGN_OR_RETURN(
        subako_nlp::hamlex::ListOffsets offsets,
        subako_nlp::hamlex::ListOffsets::From(list_offsets_data));
    return TenjiToKanaData::TrieMap{
        subako_nlp::hamlex::Trie{trie_data},
        TenjiToKanaValueDecoder{*values_data, std::move(offsets)}};
  };

  ABSL_ASSIGN_OR_RETURN(
      TenjiToKanaData::TrieMap japanese_trie,
      create_trie_map(data->japanese_trie_data(), data->japanese_values(),
                      data->japanese_value_offsets()));
  ABSL_ASSIGN_OR_RETURN(
      TenjiToKanaData::TrieMap number_trie,
      create_trie_map(data->number_trie_data(), data->number_values(),
                      data->number_value_offsets()));
  ABSL_ASSIGN_OR_RETURN(
      TenjiToKanaData::TrieMap latin_trie,
      create_trie_map(data->latin_trie_data(), data->latin_values(),
                      data->latin_value_offsets()));

  return TenjiToKanaData{std::move(japanese_trie), std::move(number_trie),
                         std::move(latin_trie)};
}

}  // namespace tenji
