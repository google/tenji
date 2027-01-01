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

// Splits the given whitespace segmentation corpus into train and test sets.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/random/uniform_int_distribution.h"
#include "absl/status/status.h"
#include "absl/status/status_macros.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "gloop/base/init_google.h"
#include "mecari/filesystem.h"
#include "tenji/whitespace/corpus.h"
#include "tenji/whitespace/corpus_io.h"

constexpr char kUsage[] = R"(Example usage:

split_corpus_train_test_main \
  --input_path=/tmp/corpus.txt \
  --test_ratio=0.1 \
  --train_output_path=/tmp/corpus_train.txt \
  --test_output_path=/tmp/corpus_test.txt
)";

ABSL_FLAG(std::string, input_path, "/dev/stdin",
          "Segmentation corpus input path.");
ABSL_FLAG(std::string, train_output_path, "",
          "Segmentation corpus training examples output path.");
ABSL_FLAG(std::string, test_output_path, "",
          "Segmentation corpus test examples output path.");
ABSL_FLAG(float, test_ratio, 0.1,
          "The ratio of test examples / total examples.");
ABSL_FLAG(int, random_seed, 1337, "Random seed.");

namespace tenji {

// We use this instead of `util_random::Shuffle` or `std::shuffle` because
// the output of `util_random::Shuffle` may change in the future, and
// the output of `std::shuffle` is stdlib implementation-defined.
template <class It, class RandGen>
void Shuffle(const It begin, const It end, RandGen* rnd) {
  auto size = std::distance(begin, end);
  for (decltype(size) i = 1; i < size; ++i) {
    std::iter_swap(begin + i,
                   begin + absl::uniform_int_distribution<int>(0, i)(*rnd));
  }
}

absl::Status Run(absl::string_view input_path,
                 absl::string_view train_output_path,
                 absl::string_view test_output_path, float test_ratio,
                 int random_seed) {
  ABSL_ASSIGN_OR_RETURN(Corpus corpus, LoadCorpus(input_path));

  const size_t n = corpus.examples.size();
  const size_t test_size = std::round(n * test_ratio);
  std::vector<std::size_t> indices;
  indices.reserve(n);
  for (std::size_t i = 0; i < n; ++i) indices.push_back(i);

  std::mt19937_64 rand_gen(random_seed);
  Shuffle(indices.begin(), indices.end(), &rand_gen);
  absl::Span<size_t> test_indices =
      absl::MakeSpan(indices).subspan(0, test_size);
  absl::c_sort(test_indices);

  ABSL_ASSIGN_OR_RETURN(
      std::unique_ptr<mecari::filesystem::WritableFile> out_train,
      mecari::filesystem::NewWritableFile(train_output_path,
                                          /*is_binary=*/true));
  auto out_test_or = mecari::filesystem::NewWritableFile(test_output_path,
                                                         /*is_binary=*/true);
  if (!out_test_or.ok()) {
    out_train->Close().IgnoreError();
    return out_test_or.status();
  }
  std::unique_ptr<mecari::filesystem::WritableFile> out_test =
      *std::move(out_test_or);

  size_t set_idx = 0;
  for (size_t i = 0; i < n; ++i) {
    mecari::filesystem::WritableFile* out_file;
    if (set_idx < test_size && i == test_indices[set_idx]) {
      ++set_idx;
      out_file = out_test.get();
    } else {
      out_file = out_train.get();
    }
    const std::string serialized(ExampleToCord(corpus.examples[i]));
    const absl::Status write_status = out_file->Write(serialized);
    if (!write_status.ok()) {
      out_train->Close().IgnoreError();
      out_test->Close().IgnoreError();
    }
    ABSL_RETURN_IF_ERROR(write_status)
        << "Failed to write example to output file";
  }
  const absl::Status train_close_status = out_train->Close();
  const absl::Status test_close_status = out_test->Close();
  ABSL_RETURN_IF_ERROR(train_close_status);
  return test_close_status;
}

}  // namespace tenji

int main(int argc, char** argv) {
  InitGoogle(kUsage, &argc, &argv, /*remove_flags=*/true);
  const auto input_path = absl::GetFlag(FLAGS_input_path);
  QCHECK(!input_path.empty()) << "--input_path not specified";
  const auto train_output_path = absl::GetFlag(FLAGS_train_output_path);
  QCHECK(!train_output_path.empty()) << "--train_output_path not specified";
  const auto test_output_path = absl::GetFlag(FLAGS_test_output_path);
  QCHECK(!test_output_path.empty()) << "--test_output_path not specified";
  const float test_ratio = absl::GetFlag(FLAGS_test_ratio);
  const int random_seed = absl::GetFlag(FLAGS_random_seed);

  QCHECK_OK(tenji::Run(input_path, train_output_path, test_output_path,
                       test_ratio, random_seed));
  return 0;
}
