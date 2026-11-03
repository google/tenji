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

#include "tenji/special_case_replacements.h"

#include <utility>

#include "absl/strings/string_view.h"
#include "gloop/util/gtl/flat_map.h"

namespace tenji::internal {
namespace {
const auto kSpecialCaseReplacements = gtl::fixed_flat_map_of<
    absl::string_view,
    std::pair<absl::string_view, /*requires_space_after*/ bool>>({
    // Special handling for degree symbol.
    // See http://tenji-sien.net/kawaraban/pdf/kawara41.pdf
    {"°", {"d", false}},
    {"℃", {"dC", false}},
    {"℉", {"dF", false}},
    // Special handling for %.
    // See http://tenji-sien.net/kawaraban/pdf/kawara41.pdf
    {"%", {"p", false}},
    {"％", {"p", false}},
    // Miscellaneous symbols.
    // These could be defined directly in tenji_data.tsv, but we
    // define them here to make the transformation more obvious.
    {"㈱", {"(カブ)", true}},
    {"©", {"(C)", true}},
    {"©️", {"(C)", true}},
    {"®", {"(R)", true}},
    {"℗", {"(P)", true}},
    {"〒", {"(ユー)", true}},
    {"〶", {"(ユー)", true}},
    {"🄋", {"(0)", true}},
    {"🄌", {"(0)", true}},
    {"①", {"(1)", true}},
    {"⑩", {"(10)", true}},
    {"⑪", {"(11)", true}},
    {"⑫", {"(12)", true}},
    {"⑬", {"(13)", true}},
    {"⑭", {"(14)", true}},
    {"⑮", {"(15)", true}},
    {"⑯", {"(16)", true}},
    {"⑰", {"(17)", true}},
    {"⑱", {"(18)", true}},
    {"⑲", {"(19)", true}},
    {"②", {"(2)", true}},
    {"⑳", {"(20)", true}},
    {"③", {"(3)", true}},
    {"④", {"(4)", true}},
    {"⑤", {"(5)", true}},
    {"⑥", {"(6)", true}},
    {"⑦", {"(7)", true}},
    {"⑧", {"(8)", true}},
    {"⑨", {"(9)", true}},
    {"ⓐ", {"(a)", true}},
    {"Ⓐ", {"(A)", true}},
    {"🅐", {"(A)", true}},
    {"ⓑ", {"(b)", true}},
    {"Ⓑ", {"(B)", true}},
    {"🅑", {"(B)", true}},
    {"ⓒ", {"(c)", true}},
    {"Ⓒ", {"(C)", true}},
    {"🄫", {"(C)", true}},
    {"🅒", {"(C)", true}},
    {"🄭", {"(CD)", true}},
    {"ⓓ", {"(d)", true}},
    {"Ⓓ", {"(D)", true}},
    {"🅓", {"(D)", true}},
    {"ⓔ", {"(e)", true}},
    {"Ⓔ", {"(E)", true}},
    {"🅔", {"(E)", true}},
    {"ⓕ", {"(f)", true}},
    {"Ⓕ", {"(F)", true}},
    {"🅕", {"(F)", true}},
    {"ⓖ", {"(g)", true}},
    {"Ⓖ", {"(G)", true}},
    {"🅖", {"(G)", true}},
    {"ⓗ", {"(h)", true}},
    {"Ⓗ", {"(H)", true}},
    {"🅗", {"(H)", true}},
    {"ⓘ", {"(i)", true}},
    {"Ⓘ", {"(I)", true}},
    {"🅘", {"(I)", true}},
    {"ⓙ", {"(j)", true}},
    {"Ⓙ", {"(J)", true}},
    {"🅙", {"(J)", true}},
    {"ⓚ", {"(k)", true}},
    {"Ⓚ", {"(K)", true}},
    {"🅚", {"(K)", true}},
    {"ⓛ", {"(l)", true}},
    {"Ⓛ", {"(L)", true}},
    {"🅛", {"(L)", true}},
    {"ⓜ", {"(m)", true}},
    {"Ⓜ", {"(M)", true}},
    {"🅜", {"(M)", true}},
    {"ⓝ", {"(n)", true}},
    {"Ⓝ", {"(N)", true}},
    {"🅝", {"(N)", true}},
    {"ⓞ", {"(o)", true}},
    {"Ⓞ", {"(O)", true}},
    {"🅞", {"(O)", true}},
    {"ⓟ", {"(p)", true}},
    {"Ⓟ", {"(P)", true}},
    {"🅟", {"(P)", true}},
    {"ⓠ", {"(q)", true}},
    {"Ⓠ", {"(Q)", true}},
    {"🅠", {"(Q)", true}},
    {"ⓡ", {"(r)", true}},
    {"Ⓡ", {"(R)", true}},
    {"🄬", {"(R)", true}},
    {"🅡", {"(R)", true}},
    {"ⓢ", {"(s)", true}},
    {"Ⓢ", {"(S)", true}},
    {"🅢", {"(S)", true}},
    {"ⓣ", {"(t)", true}},
    {"Ⓣ", {"(T)", true}},
    {"🅣", {"(T)", true}},
    {"ⓤ", {"(u)", true}},
    {"Ⓤ", {"(U)", true}},
    {"🅤", {"(U)", true}},
    {"ⓥ", {"(v)", true}},
    {"Ⓥ", {"(V)", true}},
    {"🅥", {"(V)", true}},
    {"ⓦ", {"(w)", true}},
    {"Ⓦ", {"(W)", true}},
    {"🅦", {"(W)", true}},
    {"🄮", {"(Wz)", true}},
    {"ⓧ", {"(x)", true}},
    {"Ⓧ", {"(X)", true}},
    {"🅧", {"(X)", true}},
    {"ⓨ", {"(y)", true}},
    {"Ⓨ", {"(Y)", true}},
    {"🅨", {"(Y)", true}},
    {"ⓩ", {"(z)", true}},
    {"Ⓩ", {"(Z)", true}},
    {"🅩", {"(Z)", true}},
});
}  // namespace

absl::string_view GetSpecialCaseReplacement(absl::string_view surface) {
  const auto it = kSpecialCaseReplacements.find(surface);
  if (it == kSpecialCaseReplacements.end()) return {};
  return it->second.first;
}

bool SpecialCaseReplacementRequiresSpaceAfter(absl::string_view surface) {
  const auto it = kSpecialCaseReplacements.find(surface);
  if (it == kSpecialCaseReplacements.end()) return false;
  return it->second.second;
}

}  // namespace tenji::internal
