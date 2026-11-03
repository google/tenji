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

#include "tenji/tenji_data.h"

#include <cstdint>
#include <utility>

#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/vector.h"
#include "gloop/util/status/ret_check.h"
#include "subako_nlp/hamlex/list_offsets.h"
#include "subako_nlp/hamlex/trie.h"
#include "tenji/tenji_data.lite.fbs.h"

namespace tenji {

absl::StatusOr<TenjiData> TenjiData::Create(const TenjiDataFb* data) {
  RET_QCHECK(data != nullptr);
  RET_QCHECK(data->trie_data() != nullptr);
  RET_QCHECK(data->values() != nullptr);
  RET_QCHECK(data->value_offsets() != nullptr);
  subako_nlp::hamlex::Trie keys_trie{data->trie_data()};
  ABSL_ASSIGN_OR_RETURN(
      BrailleValueDecoder decoder,
      BrailleValueDecoder::Create(*data->values(), *data->value_offsets(),
                                  *data->flags()));
  return TenjiData{{std::move(keys_trie), std::move(decoder)}};
}

absl::StatusOr<BrailleValueDecoder> BrailleValueDecoder::Create(
    const flatbuffers::Vector<uint8_t>& values_data,
    const flatbuffers::Vector<uint8_t>& list_offsets_data,
    const flatbuffers::Vector<uint16_t>& flags) {
  ABSL_ASSIGN_OR_RETURN(
      subako_nlp::hamlex::ListOffsets list_offsets,
      subako_nlp::hamlex::ListOffsets::From(&list_offsets_data));
  return BrailleValueDecoder(values_data, std::move(list_offsets),
                             absl::MakeConstSpan(flags.data(), flags.size()));
}

TenjiData::Value TenjiData::GetLongestPrefixMatch(absl::string_view str) const {
  TenjiData::TrieMap::SearchResults results = trie_map.PrefixSearch(str);
  if (results.empty()) return {};
  TenjiData::Value longest_match;
  for (const TenjiData::Value& value : results) {
    if (value.key.size() > longest_match.key.size()) longest_match = value;
  }
  return longest_match;
}

}  // namespace tenji
