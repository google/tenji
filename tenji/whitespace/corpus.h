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

#ifndef TENJI_WHITESPACE_CORPUS_H_
#define TENJI_WHITESPACE_CORPUS_H_

#include <string>
#include <vector>

namespace tenji {

// A train / eval example for the Tenji whitespace segmenter.
struct Example {
  std::string text;
  std::string text_with_spaces;
};

// A corpus of train / eval examples for the Tenji whitespace segmenter.
struct Corpus {
  std::string filename;
  std::vector<Example> examples;
};

};  // namespace tenji

#endif  // TENJI_WHITESPACE_CORPUS_H_
