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

#include "tenji/embedded_tenji_data.h"

#include "absl/base/no_destructor.h"
#include "flatbuffers/buffer.h"
#include "tenji/tenji_data.h"
#include "tenji/tenji_data.lite.fbs.h"
#include "tenji/tenji_data_embed.h"

namespace tenji {

const TenjiData& GetEmbeddedTenjiData() {
  static const absl::NoDestructor<TenjiData> kTenjiData(
      TenjiData::Create(
          flatbuffers::GetRoot<TenjiDataFb>(tenji_data_embed_create()[0].data))
          .value());
  return *kTenjiData;
}

}  // namespace tenji
