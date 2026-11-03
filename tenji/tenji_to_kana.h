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

#ifndef TENJI_TENJI_TO_KANA_H_
#define TENJI_TENJI_TO_KANA_H_

#include <string>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "unicode/edits.h"

namespace tenji {

// Converts input Japanese Braille (aka tenji, 点字) to Hiragana.
//
// Supports Braille representations of kana, spaces, numbers, Latin letter
// sequences, and punctuation. Non-Braille characters are passed through.
//
// If `edits` is given, it will be updated to reflect the replacements
// made.
absl::StatusOr<std::string> TenjiToHiragana(absl::string_view text,
                                            icu::Edits* edits = nullptr);

}  // namespace tenji

#endif  // TENJI_TENJI_TO_KANA_H_
