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

#include <memory>
#include <string>

#include "absl/log/check.h"
#include "absl/strings/string_view.h"
#include "rules_cc/cc/runfiles/runfiles.h"

namespace tenji::testing {

std::string GetDataDependencyFilepath(absl::string_view relative_path) {
  using ::rules_cc::cc::runfiles::Runfiles;
  std::string error;
  std::unique_ptr<Runfiles> runfiles(
      Runfiles::CreateForTest(BAZEL_CURRENT_REPOSITORY, &error));
  CHECK(runfiles != nullptr) << error;
  std::string resolved = runfiles->Rlocation(std::string(relative_path));
  CHECK(!resolved.empty()) << "Failed to resolve runfile: " << relative_path;
  return resolved;
}

}  // namespace tenji::testing
