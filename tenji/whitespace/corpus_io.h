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

#ifndef TENJI_WHITESPACE_CORPUS_IO_H_
#define TENJI_WHITESPACE_CORPUS_IO_H_

#include <string>
#include <vector>

#include "absl/status/statusor.h"
#include "absl/strings/cord.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "tenji/whitespace/corpus.h"

namespace tenji {

absl::StatusOr<Corpus> LoadCorpus(absl::string_view input_path);

absl::StatusOr<std::vector<Corpus>> LoadCorpora(
    absl::Span<const std::string> input_patterns);

absl::Cord ExampleToCord(const Example& example);

}  // namespace tenji

#endif  // TENJI_WHITESPACE_CORPUS_IO_H_
