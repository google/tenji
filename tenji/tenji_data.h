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

#ifndef TENJI_TENJI_DATA_H_
#define TENJI_TENJI_DATA_H_

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

#include "absl/base/attributes.h"
#include "absl/log/log.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/vector.h"
#include "subako_nlp/hamlex/list_offsets.h"
#include "subako_nlp/hamlex/trie.h"
#include "subako_nlp/hamlex/trie_map.h"
#include "tenji/tenji_data.lite.fbs.h"

namespace tenji {

// Returns the index of a Braille symbol given its code point.
constexpr uint8_t BrailleSymbolToIndex(char32_t sym) { return sym - U'⠀'; }

// Returns the UTF-8 code units for a Braille symbol given its index
// ("⠀" = 0, "⠿" = 63) in code point order.
constexpr std::array<char, 3> GetBrailleSymbolByIndex(unsigned index) {
  return {'\xE2', '\xA0', static_cast<char>(128 + index)};
}

constexpr uint8_t kSpaceIndex = BrailleSymbolToIndex(U'⠀');
constexpr uint8_t kCapitalizationMarkerIndex = BrailleSymbolToIndex(U'⠠');

// A single Braille text-to-symbols mapping value.
struct BrailleValue {
  enum Flags : uint16_t {
    kNone = 0,
    // A digit, e.g. "1" or "⁸"
    kDigit = 1,
    // A superscript digit, e.g. "⁰"
    kSuperscript = 1 << 1,
    // A subscript digit, e.g. "₀"
    kSubscript = 1 << 2,
    // A foreign character, e.g. "a" or "μ".
    kLatin = 1 << 3,
    // A symbol allowed in a quoted foreign span, e.g. ",".
    kAllowedInLatinSpan = 1 << 4,
    // A symbol allowed in a prefixed foreign word, e.g. "/" ("km/s" → "⠰⠅⠍⠌⠎").
    kAllowedInLatinWord = 1 << 5,
    // A symbol only allowed in a quoted foreign span, e.g. ";".
    kLatinContextOnly = 1 << 6,
    // In non-foreign and non-number contexts, a space is required after this
    // symbol.
    kSpaceAfterInJapaneseContext = 1 << 7,
    // In non-foreign and non-number contexts, two spaces are required after
    // this symbol.
    kTwoSpacesAfterInJapaneseContext = 1 << 8,
  };

  // A list of Braille symbol indices (see `GetBrailleSymbolByIndex`).
  absl::Span<const uint8_t> symbols;

  // A bitmask of `Flags`.
  uint16_t flags = 0;

  // Whether the value ends with a Braille space.
  bool EndsWithSpace() const {
    return !symbols.empty() && symbols.back() == kSpaceIndex;
  }

  // The number of spaces that should be inserted after this value
  // unconditionally.
  size_t NumSpacesAfterInValue() const {
    absl::Span<const uint8_t> symbols_copy = symbols;
    while (!symbols_copy.empty() && symbols_copy.back() == kSpaceIndex) {
      symbols_copy.remove_suffix(1);
    }
    return symbols.size() - symbols_copy.size();
  }

  size_t NumSpacesAfterInJapaneseContext() const {
    if (IsSpaceAfterInJapaneseContext()) return 1;
    if (IsTwoSpacesAfterInJapaneseContext()) return 2;
    return 0;
  }

  bool IsDigit() const { return flags & kDigit; }
  bool IsSuperscript() const { return flags & kSuperscript; }
  bool IsSubscript() const { return flags & kSubscript; }

  bool IsLatin() const { return flags & kLatin; }

  bool IsLatinLower() const {
    return IsLatin() && !symbols.empty() &&
           symbols[0] != kCapitalizationMarkerIndex;
  }

  bool IsLatinUpper() const {
    return IsLatin() && !symbols.empty() &&
           symbols[0] == kCapitalizationMarkerIndex;
  }

  // Whether this mapping is allowed in a quoted foreign span.
  bool IsAllowedInLatinSpan() const { return flags & kAllowedInLatinSpan; }

  // Whether this mapping is allowed in a prefixed foreign word.
  bool IsAllowedInLatinWord() const { return flags & kAllowedInLatinWord; }

  // Whether this mapping should be used only within a foreign span.
  bool IsLatinContextOnly() const { return flags & kLatinContextOnly; }

  // Whether a space is required after this mapping in non-foreign and
  // non-number contexts.
  bool IsSpaceAfterInJapaneseContext() const {
    return flags & kSpaceAfterInJapaneseContext;
  }

  // Whether two spaces are required after this mapping in non-foreign and
  // non-number contexts.
  bool IsTwoSpacesAfterInJapaneseContext() const {
    return flags & kTwoSpacesAfterInJapaneseContext;
  }

  // Whether at least one space is required after this mapping in non-foreign
  // and non-number contexts.
  bool HasSpaceAfterInJapaneseContext() const {
    return flags &
           (kSpaceAfterInJapaneseContext | kTwoSpacesAfterInJapaneseContext);
  }
};

// Decodes a BrailleValue from the underlying flatbuffer.
class BrailleValueDecoder {
 public:
  using value_type = BrailleValue;

  // The underlying flatbuffer must outlive this object.
  static absl::StatusOr<BrailleValueDecoder> Create(
      const flatbuffers::Vector<uint8_t>& values_data,
      const flatbuffers::Vector<uint8_t>& list_offsets_data,
      const flatbuffers::Vector<uint16_t>& flags);

  value_type Decode(subako_nlp::hamlex::Trie::Id id) const {
    const subako_nlp::hamlex::ListOffsets::Span span = list_offsets_.Get(id);
    return BrailleValue{values_.subspan(span.begin, span.size), flags_[id]};
  }

 private:
  BrailleValueDecoder(const flatbuffers::Vector<uint8_t>& values_data,
                      subako_nlp::hamlex::ListOffsets&& list_offsets,
                      absl::Span<const uint16_t> flags)
      : values_(values_data.data(), values_data.size()),
        list_offsets_(std::move(list_offsets)),
        flags_(flags) {}
  absl::Span<const uint8_t> values_;
  subako_nlp::hamlex::ListOffsets list_offsets_;
  absl::Span<const uint16_t> flags_;
};

// A trie map of strings to Braille values and their properties.
struct TenjiData {
  using TrieMap = subako_nlp::hamlex::TrieMap<BrailleValueDecoder>;
  using Value = TrieMap::Value;

  static absl::StatusOr<TenjiData> Create(
      const TenjiDataFb* data ABSL_ATTRIBUTE_LIFETIME_BOUND);

  // Returns the longest prefix match of `str` in the trie.
  Value GetLongestPrefixMatch(absl::string_view str) const;

  subako_nlp::hamlex::TrieMap<BrailleValueDecoder> trie_map;
};

}  // namespace tenji

#endif  // TENJI_TENJI_DATA_H_
