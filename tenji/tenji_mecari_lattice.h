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

#ifndef TENJI_TENJI_MECARI_LATTICE_H_
#define TENJI_TENJI_MECARI_LATTICE_H_

#include "mecari/japanese_lattice_mecari_pron_only.h"

namespace tenji {
using MecariLattice = mecari::JapaneseLatticeMecariPronOnly;
using MecariNode = MecariLattice::value_type;
}  // namespace tenji

#endif  // TENJI_TENJI_MECARI_LATTICE_H_
