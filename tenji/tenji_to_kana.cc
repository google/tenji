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

#include "tenji/tenji_to_kana.h"

#include <cstddef>
#include <string>
#include <utility>

#include "absl/status/status.h"
#include "absl/status/statusor.h"
#include "absl/strings/match.h"
#include "absl/strings/string_view.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/embedded_tenji_to_kana_data.h"
#include "tenji/tenji_to_kana_data.h"
#include "tenji/util.h"
#include "unicode/edits.h"

namespace tenji {

namespace {

// Braille space (U+2800).
constexpr absl::string_view kBrailleSpace = "\u2800";
// Half-width space (U+0020), used in Latin context.
constexpr absl::string_view kHalfWidthSpace = " ";
// Full-width space (U+3000), used in Japanese/number context.
constexpr absl::string_view kFullWidthSpace = "\u3000";

// (Context markers kNumStart, kLatinWordStart, kLatinSpanStart, kLatinSpanEnd,
// and kCapMarker are defined in util.h.)

enum class Context {
  kJapanese,
  kNumber,
  kLatinWord,
  kLatinSpan,
};

bool IsLatinContext(Context ctx) {
  return ctx == Context::kLatinWord || ctx == Context::kLatinSpan;
}

}  // namespace

absl::StatusOr<std::string> TenjiToHiragana(absl::string_view text,
                                            icu::Edits* edits) {
  const TenjiToKanaData& data = GetEmbeddedTenjiToKanaData();
  std::string result;
  icu::Edits internal_edits;
  Context context = Context::kJapanese;
  bool all_caps = false;
  bool next_cap = false;

  while (!text.empty()) {
    // Pass through newlines and reset context.
    if (text[0] == '\n' || text[0] == '\r') {
      result += text[0];
      internal_edits.addUnchanged(1);
      text.remove_prefix(1);
      context = Context::kJapanese;
      all_caps = false;
      next_cap = false;
      continue;
    }

    // Handle context-switching markers.
    if (absl::StartsWith(text, kNumStart)) {
      context = Context::kNumber;
      internal_edits.addReplace(kNumStart.size(), 0);
      text.remove_prefix(kNumStart.size());
      continue;
    }
    if (context == Context::kJapanese &&
        absl::StartsWith(text, kLatinWordStart)) {
      context = Context::kLatinWord;
      internal_edits.addReplace(kLatinWordStart.size(), 0);
      text.remove_prefix(kLatinWordStart.size());
      continue;
    }
    if (context == Context::kJapanese &&
        absl::StartsWith(text, kLatinSpanStart)) {
      context = Context::kLatinSpan;
      internal_edits.addReplace(kLatinSpanStart.size(), 0);
      text.remove_prefix(kLatinSpanStart.size());
      continue;
    }
    if (context == Context::kLatinSpan &&
        absl::StartsWith(text, kLatinSpanEnd)) {
      context = Context::kJapanese;
      internal_edits.addReplace(kLatinSpanEnd.size(), 0);
      text.remove_prefix(kLatinSpanEnd.size());
      all_caps = false;
      continue;
    }
    if (IsLatinContext(context) && absl::StartsWith(text, kCapMarker)) {
      text.remove_prefix(kCapMarker.size());
      if (absl::StartsWith(text, kCapMarker)) {
        all_caps = true;
        text.remove_prefix(kCapMarker.size());
        internal_edits.addReplace(kCapMarker.size() * 2, 0);
      } else {
        next_cap = true;
        internal_edits.addReplace(kCapMarker.size(), 0);
      }
      continue;
    }

    // In Japanese/number context, intercept standalone Braille space before the
    // trie lookup to produce a full-width space. In Latin context, the trie
    // maps Braille space to a half-width space, so we let the trie handle it
    // there. Note: multi-character ending with a Braille space, such as
    // "⠲⠀⠀" → "。", are handled by the trie before we ever reach this point.
    if (!IsLatinContext(context) && absl::StartsWith(text, kBrailleSpace)) {
      result += kFullWidthSpace;
      internal_edits.addReplace(kBrailleSpace.size(), kFullWidthSpace.size());
      text.remove_prefix(kBrailleSpace.size());
      // A space ends a number context.
      if (context == Context::kNumber) {
        context = Context::kJapanese;
      }
      continue;
    }

    // Select the trie for the current context.
    const TenjiToKanaData::TrieMap* current_trie = &data.japanese_trie;
    if (context == Context::kNumber) {
      current_trie = &data.number_trie;
    } else if (IsLatinContext(context)) {
      current_trie = &data.latin_trie;
    }

    // Longest-prefix trie lookup.
    auto search_results = current_trie->PrefixSearch(text);
    TenjiToKanaValue longest_match;
    absl::string_view longest_key;
    for (const auto& match : search_results) {
      if (match.key.size() > longest_key.size()) {
        longest_key = match.key;
        longest_match = match.value;
      }
    }

    if (!longest_key.empty()) {
      std::string matched_text(longest_match.text);
      if (all_caps || next_cap) {
        for (char& c : matched_text) {
          if (c >= 'a' && c <= 'z') c -= ('a' - 'A');
        }
        next_cap = false;
      }
      result += matched_text;
      internal_edits.addReplace(longest_key.size(), matched_text.size());
      text.remove_prefix(longest_key.size());

      // A space in kLatinWord context ends the word.
      if (context == Context::kLatinWord && matched_text == kHalfWidthSpace) {
        context = Context::kJapanese;
        all_caps = false;
      }
      continue;
    }

    // No trie match for a non-space character.

    // No match in current non-Japanese context: fall back to Japanese.
    if (context != Context::kJapanese) {
      context = Context::kJapanese;
      all_caps = false;
      next_cap = false;
      continue;
    }

    // Pass through non-Braille (and unknown Braille) characters unchanged.
    size_t cp_len;
    subako_nlp::DecodeUtf8(text, &cp_len);
    result.append(text.data(), cp_len);
    internal_edits.addUnchanged(cp_len);
    text.remove_prefix(cp_len);
  }

  if (edits != nullptr) {
    *edits = std::move(internal_edits);
  }
  return result;
}

}  // namespace tenji
