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

#include "tenji/web_demo/wasm_icu_init.h"

#include "absl/status/status.h"

#if defined(TENJI_EMBED_WASM_ICU_DATA) || defined(__EMSCRIPTEN__)
#include "unicode/putil.h"
#endif

#ifdef TENJI_EMBED_WASM_ICU_DATA
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>

#include "absl/status/statusor.h"
#include "absl/strings/string_view.h"
#include "tenji/web_demo/tenji_icu_wasm_data.h"
#include "tenji/web_demo/tenji_web_demo_core.h"
#include "unicode/udata.h"
#include "unicode/utypes.h"
#endif

namespace tenji::web_demo {
namespace {

struct IcuInitState {
  absl::Status status;
#ifdef TENJI_EMBED_WASM_ICU_DATA
  uint8_t* aligned_data = nullptr;
#endif
};

IcuInitState InitIcuDataOnce() {
  IcuInitState state;
#if defined(TENJI_EMBED_WASM_ICU_DATA) || defined(__EMSCRIPTEN__)
  // Prevent BCR @icu's u_getDataDirectory() fallback from invoking
  // bazel::tools::cpp::runfiles::Runfiles::Create() when no runfiles
  // environment variables are present.
  u_setDataDirectory("");
#endif
#ifdef TENJI_EMBED_WASM_ICU_DATA
  UErrorCode icu_error = U_ZERO_ERROR;
  udata_setFileAccess(UDATA_NO_FILES, &icu_error);
  if (U_FAILURE(icu_error)) {
    state.status = absl::InternalError(u_errorName(icu_error));
    return state;
  }

  StreamingXzDecompressor decompressor;
  state.status = decompressor.FeedChunk(
      absl::string_view(reinterpret_cast<const char*>(kEmbeddedIcuDataXz),
                        kEmbeddedIcuDataXzLen));
  if (!state.status.ok()) {
    return state;
  }
  absl::StatusOr<std::unique_ptr<std::string>> decoded = decompressor.Finish();
  if (!decoded.ok()) {
    state.status = decoded.status();
    return state;
  }
  const size_t size = (*decoded)->size();
  // ICU requires common data registered with udata_setCommonData() to remain
  // valid for the lifetime of the process and be 16-byte aligned.
  state.aligned_data = static_cast<uint8_t*>(
      ::operator new(size == 0 ? 1 : size, std::align_val_t{16}));
  std::memcpy(state.aligned_data, (*decoded)->data(), size);
  udata_setCommonData(state.aligned_data, &icu_error);
  if (U_FAILURE(icu_error)) {
    state.status = absl::InternalError(u_errorName(icu_error));
    return state;
  }
#endif
  state.status = absl::OkStatus();
  return state;
}

}  // namespace

absl::Status EnsureIcuDataInitialized() {
  static const IcuInitState* const state = new IcuInitState(InitIcuDataOnce());
  return state->status;
}

}  // namespace tenji::web_demo
