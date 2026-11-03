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

#include "tenji/util.h"

#include <cstddef>

#include "absl/strings/string_view.h"
#include "subako_nlp/unicode/utf8_decode.h"

namespace tenji {

bool IsSuperscriptOrSubscript(char32_t c) {
  return c == U'²' || c == U'³' || c == U'¹' ||
         // U+209F will be the highest newly assigned subscript
         // code point in the next Unicode release.
         // https://www.unicode.org/L2/L2024/24221.htm#181-C35
         (c >= U'⁰' && c <= U'\u209F');
}

bool IsAsciiOrFullwidthAscii(absl::string_view str) {
  if (str.size() == 1) return true;
  if (str.size() != 3) return false;
  const char32_t cp = subako_nlp::UnsafeFirstUtf8CodePoint(str);
  return cp >= U'\xFF01' && cp <= U'\xFF5E';
}

absl::string_view FindLongestCommonPrefixUtf8(absl::string_view a,
                                              absl::string_view b) {
  const absl::string_view a_orig = a;
  size_t prefix_len = 0;
  while (!a.empty() && !b.empty()) {
    const absl::string_view a_cp =
        subako_nlp::UnsafeConsumeFirstUtf8CodePointSlice(&a);
    const absl::string_view b_cp =
        subako_nlp::UnsafeConsumeFirstUtf8CodePointSlice(&b);
    if (a_cp != b_cp) break;
    prefix_len += a_cp.size();
  }
  return a_orig.substr(0, prefix_len);
}

absl::string_view FindLongestCommonSuffixUtf8(absl::string_view a,
                                              absl::string_view b) {
  const absl::string_view a_orig = a;
  size_t suffix_len = 0;
  while (!a.empty() && !b.empty()) {
    const absl::string_view a_cp =
        subako_nlp::UnsafeConsumeLastUtf8CodePointSlice(&a);
    const absl::string_view b_cp =
        subako_nlp::UnsafeConsumeLastUtf8CodePointSlice(&b);
    if (a_cp != b_cp) break;
    suffix_len += a_cp.size();
  }
  return a_orig.substr(a_orig.size() - suffix_len);
}

}  // namespace tenji
