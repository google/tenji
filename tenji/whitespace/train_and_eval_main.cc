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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "absl/algorithm/container.h"
#include "absl/container/flat_hash_set.h"
#include "absl/container/inlined_vector.h"
#include "absl/flags/flag.h"
#include "absl/log/check.h"
#include "absl/log/log.h"
#include "absl/status/status.h"
#include "absl/status/status_builder.h"
#include "absl/status/status_macros.h"
#include "absl/status/statusor.h"
#include "absl/strings/str_cat.h"
#include "absl/strings/string_view.h"
#include "absl/types/span.h"
#include "flatbuffers/flatbuffer_builder.h"
#include "gloop/base/init_google.h"
#include "gloop/strings/numbers.h"
#include "gloop/thread/fiber/channel.h"
#include "gloop/thread/fiber/contrib/status_bundle/status_bundle.h"
#include "gloop/thread/fiber/fiber-options.h"
#include "gloop/thread/fiber/fiber.h"
#include "gloop/thread/fiber/init-domain.h"
#include "gloop/util/gtl/comparator.h"
#include "mecari/filesystem.h"
#include "subako_nlp/flatbuffers/flatbuffers_build.h"
#include "subako_nlp/maxent/maxent_classifier.h"
#include "subako_nlp/maxent/maxent_example.h"
#include "subako_nlp/maxent/maxent_feature.h"
#include "subako_nlp/maxent/training/maxent_trainer.h"
#include "subako_nlp/maxent/training/train.h"
#include "subako_nlp/maxent/training/train_eval_mode.h"
#include "subako_nlp/unicode/icu_edits.h"
#include "subako_nlp/unicode/utf8_decode.h"
#include "tenji/japanese_to_tenji.h"
#include "tenji/kanji_numerals.h"
#include "tenji/tenji_mecari_analyzer.h"
#include "tenji/tenji_mecari_lattice.h"
#include "tenji/whitespace/candidates.h"
#include "tenji/whitespace/corpus.h"
#include "tenji/whitespace/corpus_io.h"
#include "tenji/whitespace/tenji_whitespace_feature_extractor.h"
#include "tenji/whitespace/tenji_whitespace_model.h"
#include "tenji/whitespace/tenji_whitespace_model_data.lite.fbs.h"
#include "unicode/edits.h"

ABSL_FLAG(subako_nlp::TrainEvalMode, mode, subako_nlp::TrainEvalMode::kTrain,
          "Running mode. One of {train, eval, train_and_eval}.");
ABSL_FLAG(std::string, mecari_model_path, "", "Path to the Mecari model.");
ABSL_FLAG(std::string, model_path, "",
          "Path to the TenjiWhitespaceModelDataFb flatbuffer.");
ABSL_FLAG(std::string, eval_metrics_output_path, "",
          "Output path to the eval metrics.");
ABSL_FLAG(std::vector<std::string>, corpus_paths, {},
          "Comma-separated list of files containing examples to "
          "train on (train or train_and_eval mode).");
ABSL_FLAG(std::vector<std::string>, test_corpus_paths, {},
          "Comma-separated list of files containing examples to "
          "evaluate on (eval or train_and_eval mode).");
ABSL_FLAG(std::string, debug_output_dir, "",
          "Optional path to output model debug information. Only produced if"
          " --mode=train.");

// Flags for MaxEnt params:
ABSL_FLAG(float, learning_rate, 18.0f, "MaxEnt learning rate.");
ABSL_FLAG(float, l1, 8.0f, "MaxEnt L₁ regularization strength.");

namespace tenji {
namespace {

using subako_nlp::MaxEntExample;
using subako_nlp::MaxEntFeature;
using subako_nlp::TrainEvalMode;

constexpr uint32_t kFeatureExtractorVersion = 0;

absl::StatusOr<absl::flat_hash_set<uint32_t>> GetInsertionPoints(
    absl::string_view text, absl::string_view text_with_spaces) {
  absl::flat_hash_set<uint32_t> insertion_points;
  uint32_t offset = 0;
  while (!text.empty()) {
    char32_t cp_a, cp_b;
    absl::string_view cp_a_utf8, cp_b_utf8;
    ABSL_RETURN_IF_ERROR(
        subako_nlp::ConsumeFirstUtf8CodePoint(&text, &cp_a_utf8, &cp_a));
    ABSL_RETURN_IF_ERROR(subako_nlp::ConsumeFirstUtf8CodePoint(
        &text_with_spaces, &cp_b_utf8, &cp_b));
    if (cp_a == cp_b) {
      offset += cp_a_utf8.size();
      continue;
    }
    // Sanity check: We also check this at corpus load time but just in
    // case verify it here again.
    if (cp_b != ' ') {
      return absl::StatusBuilder(absl::StatusCode::kInternal)
             << "Invalid example: [" << cp_a_utf8 << "] != [" << cp_b_utf8
             << "]";
    }
    char32_t cp_c;
    absl::string_view cp_c_utf8;
    ABSL_RETURN_IF_ERROR(subako_nlp::ConsumeFirstUtf8CodePoint(
        &text_with_spaces, &cp_c_utf8, &cp_c));
    if (cp_c != cp_a) {
      return absl::StatusBuilder(absl::StatusCode::kInternal)
             << "Invalid example: " << cp_c_utf8 << " != " << cp_a_utf8;
    }
    insertion_points.insert(offset);
    offset += cp_a_utf8.size();
  }
  return insertion_points;
}

absl::StatusOr<subako_nlp::MaxEntExample> NodeToMaxEntExample(
    const MecariLattice& lattice,
    const absl::Span<const MecariNode* const> mecari_path, size_t node_index,
    size_t subnode_index, size_t subnode_begin,
    const TenjiWhitespaceFeatureExtractor<MecariNode>& feature_extractor,
    const absl::flat_hash_set<uint32_t>& original_insertion_points,
    const icu::Edits& edits,
    absl::Span<const KanjiNumeralSpan> kanji_numeral_spans) {
  const int normalized_pos =
      lattice.text().code_point_to_utf8_index(subnode_begin);
  int original_pos = normalized_pos;
  if (edits.hasChanges()) {
    auto iter = edits.getFineIterator();
    ABSL_ASSIGN_OR_RETURN(original_pos,
                          subako_nlp::MapBack(iter, normalized_pos));
  }

  MaxEntExample example;
  example.label = original_insertion_points.contains(original_pos)
                      ? whitespace_internal::kWhitespaceModelPositiveLabel
                      : whitespace_internal::kWhitespaceModelNegativeLabel;
  std::vector<MaxEntFeature> features;
  ABSL_RETURN_IF_ERROR(feature_extractor.ExtractFeatures(
      lattice.text(), mecari_path, node_index, subnode_index, subnode_begin,
      features, kanji_numeral_spans));
  example.features = subako_nlp::ToOwnedMaxEntFeatures(features);
  return example;
}

struct Metrics {
  int true_positive = 0;
  int true_negative = 0;
  int false_positive = 0;
  int false_negative = 0;
  int total() const {
    return true_positive + true_negative + false_positive + false_negative;
  }
};

std::string MetricsToString(const Metrics& metrics) {
  return absl::StrCat(
      "True positive = ", strings::SimpleItoaWithCommas(metrics.true_positive),
      "\nTrue negative = ",
      strings::SimpleItoaWithCommas(metrics.true_negative),
      "\nFalse positive = ",
      strings::SimpleItoaWithCommas(metrics.false_positive),
      "\nFalse negative = ",
      strings::SimpleItoaWithCommas(metrics.false_negative),
      "\nTotal = ", strings::SimpleItoaWithCommas(metrics.total()),
      "\nAccuracy = ",
      static_cast<float>(metrics.true_positive + metrics.true_negative) /
          metrics.total(),
      "\nPrecision = ",
      static_cast<float>(metrics.true_positive) /
          (metrics.true_positive + metrics.false_positive),
      "\nRecall = ",
      static_cast<float>(metrics.true_positive) /
          (metrics.true_positive + metrics.false_negative),
      "\nF1 = ",
      static_cast<float>(2 * metrics.true_positive) /
          (2 * metrics.true_positive + metrics.false_positive +
           metrics.false_negative));
}

absl::Status SentenceToMaxEntExamples(
    const MecariAnalyzer& mecari_analyzer,
    const TenjiWhitespaceFeatureExtractor<MecariNode>& feature_extractor,
    const Example& example, std::vector<subako_nlp::MaxEntExample>& examples) {
  ABSL_ASSIGN_OR_RETURN(
      const absl::flat_hash_set<uint32_t> original_insertion_points,
      GetInsertionPoints(example.text, example.text_with_spaces),
      _ << "\n            text: [" << example.text << "]\text_with_spaces: ["
        << example.text_with_spaces << "]");

  icu::Edits edits;
  ABSL_ASSIGN_OR_RETURN(const std::string normalized_text,
                        NormalizeInput(example.text, &edits),
                        _ << "\ninput: [" << example.text << "]");

  MecariLattice lattice;
  ABSL_RETURN_IF_ERROR(lattice.SetText(normalized_text));

  MecariLattice mecari_lattice;
  ABSL_ASSIGN_OR_RETURN(
      auto mecari_path_vec,
      mecari_analyzer.Analyze(normalized_text, &mecari_lattice,
                              /*diagnostics=*/nullptr));
  const absl::Span<const MecariNode* const> mecari_path(mecari_path_vec);
  const std::vector<KanjiNumeralSpan> kanji_numeral_spans =
      FindKanjiNumeralSpans<MecariNode>(lattice.text(), mecari_path);

  std::vector<MaxEntFeature> features;
  for (size_t node_index = 0; node_index < mecari_path.size(); ++node_index) {
    const MecariNode& node = *mecari_path[node_index];

    {
      ABSL_ASSIGN_OR_RETURN(
          const bool is_candidate,
          IsWhitespaceInsertionCandidate(
              lattice.text(), mecari_path, node_index,
              /*subnode_index=*/0,
              /*subnode_begin=*/node.surface_begin(lattice.text()),
              kanji_numeral_spans));
      if (!is_candidate) continue;
    }

    ABSL_ASSIGN_OR_RETURN(
        examples.emplace_back(),
        NodeToMaxEntExample(
            lattice, mecari_path, node_index,
            /*subnode_index=*/0,
            /*subnode_begin=*/node.surface_begin(lattice.text()),
            feature_extractor, original_insertion_points, edits,
            kanji_numeral_spans));
    ABSL_ASSIGN_OR_RETURN(
        (const absl::InlinedVector<uint32_t, 8> subnode_begins),
        whitespace_internal::GetSubnodeTextOffsets(lattice.text(), node));
    if (!subnode_begins.empty()) {
      for (size_t i = 1; i < node.subnodes.size(); ++i) {
        ABSL_ASSIGN_OR_RETURN(
            const bool is_candidate,
            IsWhitespaceInsertionCandidate(
                lattice.text(), mecari_path, node_index,
                /*subnode_index=*/i,
                /*subnode_begin=*/subnode_begins[i], kanji_numeral_spans));
        if (!is_candidate) continue;
        ABSL_ASSIGN_OR_RETURN(
            examples.emplace_back(),
            NodeToMaxEntExample(lattice, mecari_path, node_index,
                                /*subnode_index=*/i,
                                /*subnode_begin=*/subnode_begins[i],
                                feature_extractor, original_insertion_points,
                                edits, kanji_numeral_spans));
      }
    }
  }
  return absl::OkStatus();
}

absl::StatusOr<std::vector<subako_nlp::MaxEntExample>> CorporaToMaxentExamples(
    const MecariAnalyzer& analyzer,
    const TenjiWhitespaceFeatureExtractor<MecariNode>& feature_extractor,
    absl::Span<const Corpus> corpora) {
  std::vector<subako_nlp::MaxEntExample> examples;
  for (const Corpus& corpus : corpora) {
    constexpr size_t kBatchSize = 10;
    const size_t concurrency = std::min<size_t>(
        kBatchSize, thread::DefaultDomain()->max_concurrency());
    std::vector<
        std::vector<std::pair<size_t, std::vector<subako_nlp::MaxEntExample>>>>
        outs(concurrency);
    thread::Channel<size_t> channel(/*buffer_capacity=*/corpus.examples.size());
    thread::StatusBundle bundle;
    auto& reader = *channel.reader();
    for (size_t worker_i = 0; worker_i < concurrency; ++worker_i) {
      bundle.Add([&, worker_i]() -> absl::Status {
        size_t i;
        while (reader.Read(&i)) {
          outs[worker_i].emplace_back(i,
                                      std::vector<subako_nlp::MaxEntExample>());
          ABSL_RETURN_IF_ERROR(SentenceToMaxEntExamples(
              analyzer, feature_extractor, corpus.examples[i],
              outs[worker_i].back().second))
              << "\n  in " << corpus.filename << " on line " << 2 * i + 1;
        }
        return absl::OkStatus();
      });
    }

    auto& writer = *channel.writer();
    for (size_t i = 0; i < corpus.examples.size(); ++i) writer.Write(i);
    writer.Close();

    ABSL_RETURN_IF_ERROR(bundle.Join());
    std::vector<std::pair<size_t, std::vector<subako_nlp::MaxEntExample>>>
        examples_with_index;
    for (size_t worker_i = 0; worker_i < concurrency; ++worker_i) {
      absl::c_move(outs[worker_i], std::back_inserter(examples_with_index));
    }
    absl::c_sort(examples_with_index, gtl::OrderByFirst());
    for (auto& [i, sentence_examples] : examples_with_index) {
      absl::c_move(sentence_examples, std::back_inserter(examples));
    }
  }
  return examples;
}

absl::Status Run(TrainEvalMode mode, absl::string_view mecari_model_path,
                 absl::Span<const std::string> corpus_paths,
                 absl::Span<const std::string> test_corpus_paths,
                 const subako_nlp::MaxEntTrainingParams& training_params,
                 absl::string_view model_path,
                 absl::string_view eval_metrics_output_path,
                 absl::string_view debug_output_dir) {
  QCHECK(!mecari_model_path.empty()) << "--mecari_model_path is required";
  auto model_data = std::make_unique<std::string>();
  ABSL_RETURN_IF_ERROR(mecari::filesystem::GetContents(
      mecari_model_path, model_data.get(), /*is_binary=*/true));
  ABSL_ASSIGN_OR_RETURN(
      auto resources,
      MecariAnalyzerOwnedResources::BuildFromRoot(std::move(model_data)));
  MecariAnalyzer analyzer{std::move(resources)};

  if (mode == subako_nlp::TrainEvalMode::kTrain ||
      mode == subako_nlp::TrainEvalMode::kTrainAndEval) {
    ABSL_ASSIGN_OR_RETURN(std::vector<Corpus> train_corpora,
                          LoadCorpora(corpus_paths));
    const TenjiWhitespaceFeatureExtractor<MecariNode> feature_extractor{
        /*version=*/kFeatureExtractorVersion};
    LOG(INFO) << "Preparing training data...";
    ABSL_ASSIGN_OR_RETURN(
        std::vector<subako_nlp::MaxEntExample> train,
        CorporaToMaxentExamples(analyzer, feature_extractor, train_corpora));
    train_corpora.clear();

    LOG(INFO) << "Training...";
    ABSL_ASSIGN_OR_RETURN(
        auto train_result,
        subako_nlp::TrainMaxEntClassifier(
            {{std::string(whitespace_internal::kWhitespaceModelKey),
              std::move(train)}},
            training_params));

    flatbuffers::FlatBufferBuilder fbb;
    FinishTenjiWhitespaceModelDataFbBuffer(
        fbb, CreateTenjiWhitespaceModelDataFb(
                 fbb, /*version=*/kFeatureExtractorVersion,
                 subako_nlp::CreateVectorFromFlatBufferBuilder(
                     train_result.data_fbb, &fbb)));
    ABSL_RETURN_IF_ERROR(mecari::filesystem::SetContents(
        model_path,
        absl::string_view(reinterpret_cast<const char*>(fbb.GetBufferPointer()),
                          fbb.GetSize()),
        /*is_binary=*/true));
    if (!debug_output_dir.empty()) {
      return absl::UnimplementedError(
          "--debug_output_dir is not supported in open-source builds.");
    }
  }

  if (mode == subako_nlp::TrainEvalMode::kEval ||
      mode == subako_nlp::TrainEvalMode::kTrainAndEval) {
    ABSL_ASSIGN_OR_RETURN(std::vector<Corpus> test_corpora,
                          LoadCorpora(test_corpus_paths));
    ABSL_ASSIGN_OR_RETURN(
        const std::string model_data,
        mecari::filesystem::GetContents(model_path, /*is_binary=*/true));
    ABSL_ASSIGN_OR_RETURN(const subako_nlp::MaxEntClassifier classifier,
                          subako_nlp::MaxEntClassifier::Create(
                              GetTenjiWhitespaceModelDataFb(model_data.data())
                                  ->maxent_classifier_nested_root()));
    const TenjiWhitespaceFeatureExtractor<MecariNode> feature_extractor{
        /*version=*/GetTenjiWhitespaceModelDataFb(model_data.data())
            ->version()};

    ABSL_ASSIGN_OR_RETURN(
        std::vector<subako_nlp::MaxEntExample> test_examples,
        CorporaToMaxentExamples(analyzer, feature_extractor, test_corpora));
    test_corpora.clear();

    LOG(INFO) << "Evaluating...";
    Metrics metrics;
    for (const MaxEntExample& example : test_examples) {
      if (classifier.Classify(whitespace_internal::kWhitespaceModelKey,
                              subako_nlp::AsMaxEntFeatures(example.features)) ==
          example.label) {
        if (example.label ==
            whitespace_internal::kWhitespaceModelPositiveLabel) {
          ++metrics.true_positive;
        } else {
          ++metrics.true_negative;
        }
      } else {
        if (example.label ==
            whitespace_internal::kWhitespaceModelPositiveLabel) {
          ++metrics.false_negative;
        } else {
          ++metrics.false_positive;
        }
      }
    }
    std::string metrics_str = MetricsToString(metrics);
    LOG(INFO) << "Metrics:\n" << metrics_str;
    if (!eval_metrics_output_path.empty()) {
      metrics_str += '\n';
      ABSL_RETURN_IF_ERROR(mecari::filesystem::SetContents(
          eval_metrics_output_path, metrics_str, /*is_binary=*/true));
    }
  }

  return absl::OkStatus();
}

subako_nlp::MaxEntTrainingParams TrainingParamsFromFlags() {
  subako_nlp::MaxEntTrainingParams training_params;
  training_params.learning_rate = absl::GetFlag(FLAGS_learning_rate);
  training_params.l1_regularization_strength = absl::GetFlag(FLAGS_l1);
  training_params.fail_if_always_predicts_same_class = false;
  training_params.log_every_n_epochs = 10;
  training_params.stop_at_loss_delta = 0.1;
  training_params.class_order = {
      std::string(whitespace_internal::kWhitespaceModelPositiveLabel),
      std::string(whitespace_internal::kWhitespaceModelNegativeLabel)};
  return training_params;
}

}  // namespace
}  // namespace tenji

int main(int argc, char* argv[]) {
  InitGoogle(argv[0], &argc, &argv, /*remove_flags=*/true);
  thread::TreeOptions tree_options;
  tree_options.set_max_cpu_slots(thread::DefaultDomain()->max_concurrency());
  thread::NewTree(tree_options, []() {
    QCHECK_OK(tenji::Run(
        absl::GetFlag(FLAGS_mode), absl::GetFlag(FLAGS_mecari_model_path),
        absl::GetFlag(FLAGS_corpus_paths),
        absl::GetFlag(FLAGS_test_corpus_paths),
        tenji::TrainingParamsFromFlags(), absl::GetFlag(FLAGS_model_path),
        absl::GetFlag(FLAGS_eval_metrics_output_path),
        absl::GetFlag(FLAGS_debug_output_dir)));
  })->Join();
  return 0;
}
