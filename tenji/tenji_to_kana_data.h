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

#ifndef TENJI_TENJI_TO_KANA_DATA_H_
#define TENJI_TENJI_TO_KANA_DATA_H_

#include <cstdint>
#include <utility>

#include "absl/base/attributes.h"
#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/vector.h"
#include "subako_nlp/hamlex/list_offsets.h"
#include "subako_nlp/hamlex/trie.h"
#include "subako_nlp/hamlex/trie_map.h"
#include "tenji/tenji_to_kana_data.lite.fbs.h"

namespace tenji {

// A single Braille-to-text mapping value (for tenji-to-kana conversion).
struct TenjiToKanaValue {
  absl::string_view text;
};

// Decodes a TenjiToKanaValue from the underlying flatbuffer.
class TenjiToKanaValueDecoder {
 public:
  using value_type = TenjiToKanaValue;

  TenjiToKanaValueDecoder(const flatbuffers::Vector<uint8_t>& values_data,
                          subako_nlp::hamlex::ListOffsets&& list_offsets)
      : values_(values_data.data(), values_data.size()),
        list_offsets_(std::move(list_offsets)) {}

  value_type Decode(subako_nlp::hamlex::Trie::Id id) const {
    const subako_nlp::hamlex::ListOffsets::Span span = list_offsets_.Get(id);
    return TenjiToKanaValue{absl::string_view(
        reinterpret_cast<const char*>(values_.data() + span.begin), span.size)};
  }

 private:
  absl::Span<const uint8_t> values_;
  subako_nlp::hamlex::ListOffsets list_offsets_;
};

// Data for converting Tenji (Japanese Braille) back to Kana.
struct TenjiToKanaData {
  using TrieMap = subako_nlp::hamlex::TrieMap<TenjiToKanaValueDecoder>;

  static absl::StatusOr<TenjiToKanaData> Create(
      const TenjiToKanaDataFb* data ABSL_ATTRIBUTE_LIFETIME_BOUND);

  TrieMap japanese_trie;
  TrieMap number_trie;
  TrieMap latin_trie;
};

}  // namespace tenji

#endif  // TENJI_TENJI_TO_KANA_DATA_H_
