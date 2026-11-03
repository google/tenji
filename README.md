# Tenji

Tenji (点字) is a C++20 Japanese Text-to-Braille library.

Tenji runs entirely on the CPU, is thread-safe, and its models can be
memory-mapped.

Japanese Braille, also known as Tenji, is non-trivial to produce from text.
Tenji is phonemic in nature and is similar to kana with spaces.

This library handles Text-to-Braille conversion in a 2-step process:

1.  Japanese text pronunciations are produced using the Tenji variant of the
    [Mecari] model, then spaces are inserted using a Tenji whitespace insertion
    model (a maximum-entropy classifier powered by [Subako NLP]):

    `東京の23区` → `とーきょーの 23く`

2.  The output of step 1 is converted to Braille using a rule-based system:

    `とーきょーの 23く` → `⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩`

This separation into 2 steps allows the user to choose a different library for
step 2.

For both steps, this library provides granular alignment between input and
output via [`icu::Edits`]. In the example above, alignment for step 1 is:

Input      | `東`  | `京`   | `の` | *(inserted)* | `2` | `3` | `区`
:--------- | :--: | :---: | :-: | :----------: | :-: | :-: | :-:
**Output** | `とー` | `きょー` | `の` | `(space)`    | `2` | `3` | `く`

Alignment for step 2 is:

Input      | `と` | `ー` | `きょ` | `ー` | `の` | `(space)` | *(inserted)* | `2` | `3` | `く`
:--------- | :-: | :-: | :--: | :-: | :-: | :-------: | :----------: | :-: | :-: | :-:
**Output** | `⠞` | `⠒` | `⠈⠪` | `⠒` | `⠎` | `⠀`       | `⠼`          | `⠃` | `⠉` | `⠩`

Inverse conversion from Japanese Braille back to Hiragana is also provided.

[Mecari]: https://github.com/google/mecari
[Subako NLP]: https://github.com/google/subako-nlp
[`icu::Edits`]: https://unicode-org.github.io/icu-docs/apidoc/released/icu4c/classicu_1_1Edits.html

## Models

Trained models can be found in GitHub Releases. The training data for these
models is not open-source, but the trained models are available under the Apache
2 license.

Using `JapaneseToTenjiConverter` requires ~18 MiB of uncompressed model files:

1.  `ja_tenji_whitespace.bin` (~2.5 MiB, in
    [Tenji Releases](https://github.com/google/tenji/releases)) — whitespace
    insertion model. See
    [tenji/whitespace/README.md](tenji/whitespace/README.md).
2.  `mecari_tenji.bin` (~15 MiB, distributed as `mecari_tenji.bin.xz` in
    [Mecari Releases](https://github.com/google/mecari/releases)) — Tenji
    variant of the Mecari pronunciation model.
3.  `mecari_pron_aligner.bin` (~500 KiB, in
    [Mecari Releases](https://github.com/google/mecari/releases)) — fine-grained
    kanji-to-reading alignment model. Optional (pass `nullptr` if
    character-level alignment within multi-kanji tokens is not needed).

The models are memory-mappable FlatBuffers, making them suitable for on-device
use (`KanaToTenji` and `TenjiToHiragana` have their lookup tables embedded and
do not require external model files).

## Usage

First, load the uncompressed model data whichever way you prefer. The model data
is memory-mappable, so passing a pointer to the memory-mapped buffer is enough:

```c++
const void* mecari_flatbuffer = ...;
const void* tenji_whitespace_flatbuffer = ...;
const void* pron_aligner_flatbuffer = ...;  // Optional; may be nullptr.
```

Then, initialize the converter (`tenji/japanese_to_tenji_converter.h`):

```c++
// FlatBuffer arguments must outlive the converter.
ABSL_ASSIGN_OR_RETURN(auto ja_to_tenji_converter,
                      tenji::JapaneseToTenjiConverter<>::Create(
                          mecari_flatbuffer, tenji_whitespace_flatbuffer,
                          pron_aligner_flatbuffer));
```

Use the converter to obtain kana with spaces:

```c++
const absl::string_view input = "東京の23区";

// Without alignment:
// "東京の23区" → "とーきょーの 23く"
ABSL_ASSIGN_OR_RETURN(std::string kana,
                      ja_to_tenji_converter.ToKanaForTenji(input));

// With alignment:
icu::Edits edits;
// "東京の23区" → "とーきょーの 23く"
ABSL_ASSIGN_OR_RETURN(std::string kana,
                      ja_to_tenji_converter.ToKanaForTenji(input, &edits));
```

Convert the kana to Braille (`tenji/kana_to_tenji.h`):

```c++
// "とーきょーの 23く" → "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩"
ABSL_ASSIGN_OR_RETURN(std::string tenji,
                      tenji::KanaToTenji(kana, &edits));
```

Alternatively, convert the input directly to Braille:

```c++
icu::Edits edits;
// "東京の23区" → "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩"
ABSL_ASSIGN_OR_RETURN(std::string tenji,
                      ja_to_tenji_converter.ToTenji(input, &edits));
```

### Inverse conversion (Tenji → Hiragana)

`tenji::TenjiToHiragana` (`tenji/tenji_to_kana.h`) converts Japanese Braille
back to Hiragana:

```c++
// "⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩" → "とーきょーの　23く"
ABSL_ASSIGN_OR_RETURN(std::string text,
                      tenji::TenjiToHiragana("⠞⠒⠈⠪⠒⠎⠀⠼⠃⠉⠩"));

// This function can also populate edits:
icu::Edits edits;
ABSL_ASSIGN_OR_RETURN(std::string text,
                      tenji::TenjiToHiragana("⠞⠒", &edits));
```

## Web Demo

Try the interactive client-side WebAssembly demo at
[https://google.github.io/tenji/](https://google.github.io/tenji/), or see
[`tenji/web_demo/README.md`](tenji/web_demo/README.md) for instructions on
building and running it locally with Bazel.

## Building and Testing

Tenji uses [Bazel] and requires a C++20 Clang toolchain.

```bash
bazel test //...
```

Tenji is currently clang-only due to its dependency on [Gloop].

[Bazel]: https://bazel.build/
[Gloop]: https://github.com/abseil/gloop

## History

Tenji was developed primarily by [Gleb Mazovetskiy](https://github.com/glebm)
with input from [Taku Kudo](https://github.com/taku910) and guidance from
[Masanori Kiriake](https://github.com/ji6czd), who also prepared the whitespace
insertion bootstrap training corpus, in 2025.

## Disclaimer

This is not an official Google Product.

## License

Unless explicitly noted otherwise, everything is released under the Apache2
license.

See the LICENSE file for the full license text.
