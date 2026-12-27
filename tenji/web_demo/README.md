# Tenji WebAssembly Demo

Interactive client-side WebAssembly demo for
[Tenji](https://github.com/google/tenji) — a C++20 Japanese Text-to-Braille (点字)
library — compiled with Emscripten and bundled with TypeScript +
[`<subako-nlp-text-lattice>`](https://github.com/google/subako-nlp).

## Features

-   **3 interactive conversion modes**
    (`?mode=ja_to_tenji|kana_to_tenji|tenji_to_kana`):
    -   **Japanese → Tenji** (**default**) — end-to-end Japanese text to Unicode
        Braille conversion using the Tenji variant of
        [Mecari](https://github.com/google/mecari) (`mecari_tenji.bin`), the
        MaxEnt Tenji whitespace insertion model (`ja_tenji_whitespace.bin`), and
        optional fine-grained kanji-to-reading alignment
        (`mecari_pron_aligner.bin`).
    -   **Kana → Tenji** — rule-based spaced Kana to Unicode Braille conversion
        (`tenji::KanaToTenji`) with embedded lookup tables and zero external
        model downloads.
    -   **Tenji → Hiragana** — rule-based Japanese Braille back to Hiragana
        conversion (`tenji::TenjiToHiragana`) with embedded lookup tables and
        zero external model downloads.
-   **Synchronized span alignment (`icu::Edits`)**:
    -   3-way hover highlighting across **Tenji**, **Spaced kana**, and
        **Aligned Japanese** in `Japanese → Tenji` mode (with toggleable
        `Fine-grained alignment` `?coarse=1`, `Show kana` `?kana=0`, and
        `Highlight spaces` `?spaces=1`), plus 2-way hover highlighting in
        `Kana → Tenji` and `Tenji → Hiragana` modes.
    -   Plain-text **Copy** outputs pure Unicode Braille (`U+2800`–`U+28FF`) or
        Hiragana.
-   **Installable PWA & offline reload**: provides a Web App Manifest
    (`manifest.webmanifest`) and maskable/standard icons for standalone desktop
    and mobile installation, caches downloaded model files in browser
    `CacheStorage` (`HEAD` freshness check via `ETag` / `Last-Modified` +
    `Content-Length` when online), and precaches the app shell (`sw.js`) so the
    demo works offline across reloads.
-   **Optional
    [`mcorpus`](https://github.com/google/mecari/blob/main/mecari/mcorpus/README.md)
    constraints input (`?format=mcorpus`)**: plain text by default in
    `Japanese → Tenji` mode, with an opt-in **Constraints** toggle below the
    input that reveals inline examples and a link to the `mcorpus` syntax
    documentation. Constraints and `#` comments end at the line break. Tenji
    joins the lines with newlines, then normalizes and analyzes the whole input
    just like plain text. Annotate words or punctuation, not whitespace alone.
-   **Collapsible Analysis Internals (`?internals=1`)** with lazy DOM rendering
    in `Japanese → Tenji` mode:
    -   **Input Normalization** (`NormalizeAndRewrite` + `icu::Edits`) 2-row
        diff table (`Original` / `Normalized`).
    -   **Annotated**: serialized single-line `mcorpus` output plus plain
        sentence text when constraints mode is enabled, each with a copy button.
    -   **Mecari Lattice** (joint SUW tokenization & Tenji pronunciation
        structured perceptron paths) rendered with `<subako-nlp-text-lattice>`.
    -   **Whitespace Insertion** (MaxEnt boundary probability & top weighted
        feature contributions for each candidate space boundary).

## Running Locally

Build the WebAssembly demo with Bazel, stage the static site into a temporary
directory, and start a local HTTP server on port 8000:

```bash
./tenji/web_demo/run.sh
```

Options:

-   `--port <port>`: HTTP port to listen on (default: `8000` or `$PORT`).
-   `--host <host>`: Bind address passed to `python3 -m http.server --bind`.
-   `--dir <dir>`: Staging directory (default: `/tmp/tenji_web_demo`).
-   `--models_dir <dir>`: Directory containing local model files (`run.sh`
    symlinks them into `./models/`).

To build and stage a self-contained static directory (copying model files by
default) without starting a server:

```bash
./tenji/web_demo/build_and_copy_to.sh /tmp/tenji_web_demo_site
```

Pass `--symlink-models` to `build_and_copy_to.sh` to symlink model files instead
of copying them.

### Model Files

`Kana → Tenji` and `Tenji → Hiragana` use embedded lookup tables and work
without external model files. `Japanese → Tenji` loads `mecari_tenji.bin`,
`ja_tenji_whitespace.bin`, and optional `mecari_pron_aligner.bin` from
same-origin `./models/` (or from `?models_base_url=...` when specified in the
URL). On GitHub Pages, `./models/` is populated automatically during deployment
from the latest [Tenji](https://github.com/google/tenji/releases) and
[Mecari](https://github.com/google/mecari/releases) GitHub Releases.

When running locally, download `ja_tenji_whitespace.bin` from the latest
[Tenji Release](https://github.com/google/tenji/releases) and
`mecari_tenji.bin` + `mecari_pron_aligner.bin` from the latest
[Mecari Release](https://github.com/google/mecari/releases) into a directory and
pass `--models_dir /path/to/dir` to `./tenji/web_demo/run.sh` (or
`./tenji/web_demo/build_and_copy_to.sh`).
