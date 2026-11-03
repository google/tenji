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

#include "tenji/whitespace/corpus_io.h"

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/ascii.h"
#include "absl/strings/cord.h"
#include "absl/strings/str_replace.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/thread/fiber/contrib/status_bundle/status_bundle.h"
#include "mecari/filesystem.h"
#include "tenji/whitespace/corpus.h"

namespace tenji {

absl::StatusOr<Corpus> LoadCorpus(absl::string_view input_path) {
  Corpus corpus{.filename = std::string(input_path)};
  ABSL_ASSIGN_OR_RETURN(
      std::unique_ptr<mecari::filesystem::ReadableFile> input_file,
      mecari::filesystem::NewReadableFileAsStatusOr(input_path,
                                                    /*is_binary=*/true));
  size_t line_num = 0;
  std::string line;
  while (input_file->ReadLine(&line)) {
    ++line_num;
    switch (line_num % 2) {
      case 1:
        corpus.examples.emplace_back(
            Example{.text = std::string(absl::StripAsciiWhitespace(line))});
        break;
      case 0:
        Example& example = corpus.examples.back();
        example.text_with_spaces = absl::StripAsciiWhitespace(line);
        if (absl::StrReplaceAll(example.text, {{" ", ""}}) !=
            absl::StrReplaceAll(example.text_with_spaces, {{" ", ""}})) {
          return absl::StatusBuilder(absl::StatusCode::kInvalidArgument)
                 << "Invalid example: the text in " << input_path << " on "
                 << (line_num - 1)
                 << " is different from the subsequent line:\n"
                 << example.text << "\n"
                 << example.text_with_spaces;
        }
        break;
    }
  }
  ABSL_RETURN_IF_ERROR(input_file->status());
  return corpus;
}

absl::StatusOr<std::vector<Corpus>> LoadCorpora(
    absl::Span<const std::string> input_patterns) {
  std::vector<std::string> input_paths;
  for (const std::string& input_pattern : input_patterns) {
    ABSL_ASSIGN_OR_RETURN(std::vector<std::string> matched,
                          mecari::filesystem::Match(input_pattern));
    input_paths.insert(input_paths.end(), matched.begin(), matched.end());
  }
  std::vector<Corpus> corpora(input_paths.size());
  thread::StatusBundle bundle;
  for (size_t i = 0; i < input_paths.size(); ++i) {
    bundle.Add([&corpora, &input_paths, i]() -> absl::Status {
      ABSL_ASSIGN_OR_RETURN(corpora[i], LoadCorpus(input_paths[i]));
      return absl::OkStatus();
    });
  }
  ABSL_RETURN_IF_ERROR(bundle.Join());
  return corpora;
}

absl::Cord ExampleToCord(const Example& example) {
  absl::Cord cord;
  cord.Append(example.text);
  cord.Append("\n");
  cord.Append(example.text_with_spaces);
  cord.Append("\n");
  return cord;
}

}  // namespace tenji
