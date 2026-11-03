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

#include "tenji/embedded_tenji_to_kana_data.h"

#include <utility>

#include "absl/base/no_destructor.h"
#include "absl/log/check.h"
#include "flatbuffers/buffer.h"
#include "tenji/tenji_to_kana_data.h"
#include "tenji/tenji_to_kana_data.lite.fbs.h"
#include "tenji/tenji_to_kana_data_embed.h"

namespace tenji {

const TenjiToKanaData& GetEmbeddedTenjiToKanaData() {
  static const absl::NoDestructor<TenjiToKanaData> kEmbeddedTenjiToKanaData([] {
    const auto& data = tenji_to_kana_data_embed_create();
    const TenjiToKanaDataFb* data_fb =
        flatbuffers::GetRoot<TenjiToKanaDataFb>(data[0].data);
    auto status_or_data = TenjiToKanaData::Create(data_fb);
    CHECK_OK(status_or_data.status());
    return std::move(status_or_data).value();
  }());
  return *kEmbeddedTenjiToKanaData;
}

}  // namespace tenji
