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

#ifndef TENJI_TENJI_TSV_READER_H_
#define TENJI_TENJI_TSV_READER_H_

#include <cstdint>
#include <string>
#include <vector>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"

namespace tenji {

// A single entry from the tenji data TSV file.
struct TsvEntry {
  // The text representation (e.g. "あ", "a", "1", "。").
  std::string text;
  // The Braille representation (with "␣" substituted with U+2800 Braille
  // space).
  std::string braille;
  // A bitmask of BrailleValue::Flags.
  uint16_t flags;
};

// Parses a comma-separated flags string into a BrailleValue::Flags bitmask.
absl::StatusOr<uint16_t> ParseTsvFlags(absl::string_view flags);

// Reads the tenji data TSV file at `filename` and returns the entries.
// Skips the header row. Empty lines are skipped.
absl::StatusOr<std::vector<TsvEntry>> ReadTenjiTsv(absl::string_view filename);

}  // namespace tenji

#endif  // TENJI_TENJI_TSV_READER_H_
