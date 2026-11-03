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

#include "tenji/testing/get_runfiles_dir.h"

#include <string>

#include "absl/status/status_matchers.h"
#include "gloop/util/task/status_matchers.h"
#include "gmock/gmock.h"
#include "gtest/gtest.h"
#include "mecari/filesystem.h"
#include "protobuf-matchers/protocol-buffer-matchers.h"

namespace tenji::testing {
namespace {

using ::testing::IsEmpty;
using ::testing::Not;

TEST(GetRunfilesDirTest, ResolvesDataDependency) {
  const std::string path =
      GetDataDependencyFilepath("tenji/tenji/tenji_data.tsv");
  ABSL_ASSERT_OK_AND_ASSIGN(const std::string contents,
                            mecari::filesystem::GetContents(path));
  EXPECT_THAT(contents, Not(IsEmpty()));
}

}  // namespace
}  // namespace tenji::testing
