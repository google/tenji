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

#include "tenji/tenji_tsv_reader.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/str_split.h"
#include "absl/strings/string_view.h"
#include "absl/strings/strip.h"
#include "mecari/filesystem.h"
#include "tenji/tenji_data.h"

namespace tenji {

absl::StatusOr<uint16_t> ParseTsvFlags(absl::string_view flags) {
  if (flags.empty()) return 0;
  uint16_t result = 0;
  for (const absl::string_view flag : absl::StrSplit(flags, ',')) {
    if (flag == "AllowedInLatinSpan") {
      result |= BrailleValue::kAllowedInLatinSpan;
    } else if (flag == "AllowedInLatinWord") {
      result |= BrailleValue::kAllowedInLatinWord;
    } else if (flag == "LatinContextOnly") {
      result |= BrailleValue::kLatinContextOnly;
    } else if (flag == "Digit") {
      result |= BrailleValue::kDigit;
    } else if (flag == "Superscript") {
      result |= BrailleValue::kSuperscript;
    } else if (flag == "Subscript") {
      result |= BrailleValue::kSubscript;
    } else if (flag == "Latin") {
      result |= BrailleValue::kLatin;
    } else if (flag == "SpaceAfterInJapaneseContext") {
      result |= BrailleValue::kSpaceAfterInJapaneseContext;
    } else if (flag == "TwoSpacesAfterInJapaneseContext") {
      result |= BrailleValue::kTwoSpacesAfterInJapaneseContext;
    } else {
      return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
             << "Unknown flag: [" << flag << "]";
    }
  }
  return result;
}

absl::StatusOr<std::vector<TsvEntry>> ReadTenjiTsv(absl::string_view filename) {
  std::vector<TsvEntry> entries;
  ABSL_ASSIGN_OR_RETURN(
      std::unique_ptr<mecari::filesystem::ReadableFile> file,
      mecari::filesystem::NewReadableFileAsStatusOr(filename,
                                                    /*is_binary=*/true));
  size_t line_num = 0;
  std::string raw_line;
  while (file->ReadLine(&raw_line)) {
    const absl::string_view line = absl::StripSuffix(raw_line, "\r");
    ++line_num;
    if (line_num == 1) continue;  // skip header
    auto fields = absl::StrSplit(line, '\t');
    auto it = fields.begin();
    if (it == fields.end()) {
      return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
             << "Line " << line_num << " is empty";
    }
    absl::string_view text = *it++;
    if (it == fields.end()) {
      return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
             << "Line " << line_num << " has no value: [" << line << "]";
    }
    absl::string_view braille = *it++;
    uint16_t flags = 0;
    if (it != fields.end()) {
      ABSL_ASSIGN_OR_RETURN(flags, ParseTsvFlags(*it++),
                            _ << "Line " << line_num);
    }
    entries.push_back(TsvEntry{
        .text = std::string(text),
        .braille = absl::StrReplaceAll(braille, {{"␣", "\u2800"}}),
        .flags = flags,
    });
  }
  ABSL_RETURN_IF_ERROR(file->status());
  return entries;
}

}  // namespace tenji
