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

#ifndef TENJI_KANA_TO_TENJI_H_
#define TENJI_KANA_TO_TENJI_H_

#include <cstddef>
#include <string>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "unicode/edits.h"

namespace tenji {

// Converts input kana to Japanese Braille (aka tenji, 点字).
//
// Supports kana, spaces, numbers, Latin letter sequences, and punctuation.
// Braille symbols are passed through.
// Other symbols are omitted.
//
// If `edits` is given, it will be updated to reflect the replacements
// made. Note that `edits` must already be populated: the edits made here are
// composed with the existing edits.
absl::StatusOr<std::string> KanaToTenji(absl::string_view text,
                                        icu::Edits* edits = nullptr);

// Returns the length in bytes of the prefix of `text` that is supported by
// KanaToTenji.
size_t KanaToTenjiSupportedPrefixLen(absl::string_view text);

// Returns true if the given `str` has a trailing space in the Tenji
// representation.
bool HasTrailingSpaceInTenji(absl::string_view str);

}  // namespace tenji

#endif  // TENJI_KANA_TO_TENJI_H_
