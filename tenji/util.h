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

#ifndef TENJI_UTIL_H_
#define TENJI_UTIL_H_

#include "absl/strings/string_view.h"

namespace tenji {

// Braille context markers used in both encoding and decoding directions.

// Number context start marker (⠼, U+283C).
inline constexpr absl::string_view kNumStart = "\u283C";

// Single Latin-script word start marker (⠰, U+2830).
inline constexpr absl::string_view kLatinWordStart = "\u2830";

// Latin-script span start marker (⠦, U+2826).
inline constexpr absl::string_view kLatinSpanStart = "\u2826";

// Latin-script span end marker (⠴, U+2834).
inline constexpr absl::string_view kLatinSpanEnd = "\u2834";

// Capitalisation marker (⠠, U+2820).
inline constexpr absl::string_view kCapMarker = "\u2820";

// Returns whether `cp` is a superscript or subscript (e.g. ², ⁿ).
bool IsSuperscriptOrSubscript(char32_t c);

// Returns whether `str` is a single ASCII 7-bit characters or the
// equivalent full-width characters.
bool IsAsciiOrFullwidthAscii(absl::string_view str);

// Whether the node is a `-` representing a minus sign.
template <typename MecariNodeT>
bool IsMinusSign(const MecariNodeT& node) {
  return node.surface() == "-" && node.subnodes.size() == 1 &&
         node.subnodes[0].pron() == "まいなす";
}

// Returns the longest common prefix of whole code points of `a` and `b`.
// `a` and `b` must be valid UTF-8.
absl::string_view FindLongestCommonPrefixUtf8(absl::string_view a,
                                              absl::string_view b);

// Returns the longest common suffix of whole code points of `a` and `b`.
// `a` and `b` must be valid UTF-8.
absl::string_view FindLongestCommonSuffixUtf8(absl::string_view a,
                                              absl::string_view b);

}  // namespace tenji

#endif  // TENJI_UTIL_H_
