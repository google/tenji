# Tenji (Japanese Braille) Whitespace Insertion Model

Tenji requires spaces to be inserted between certain words.

Japanese text does not have spaces between words, and the definition of a word
here is specific to tenji.

The whitespace insertion model decides whether a space is needed between two
adjacent Mecari nodes.

Training/evaluation data is in the following plain text format:

```
original sentence 1
sentence 1 with spaces inserted in the correct places
original sentence 2
sentence 2 with spaces inserted in the correct places
...
```

For example:

```
ご飯を食う
ご飯を 食う
現在は、分かち書きは形態素解析に依存しています。
現在は、分かち書きは 形態素 解析に 依存 して います。
```

## Training

To train and evaluate a whitespace model on a corpus, run:

```bash
bazel run //tenji/whitespace:train_and_eval_main -- \
  --mode=train_and_eval \
  --mecari_model_path=/path/to/mecari_model.fb \
  --corpus_paths=/path/to/train.txt \
  --test_corpus_paths=/path/to/test.txt \
  --model_path=/tmp/tenji_whitespace.bin
```
