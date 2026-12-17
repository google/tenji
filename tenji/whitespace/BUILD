# Copyright 2026 Google LLC.
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@subako_nlp//subako_nlp/bazel:flatbuffers.bzl", "cc_lite_flatbuffers_library", "flatbuffers_library")

package(
    default_applicable_licenses = ["//tenji:license"],
    default_visibility = ["//visibility:public"],
)

cc_library(
    name = "corpus",
    hdrs = ["corpus.h"],
)

cc_library(
    name = "corpus_io",
    srcs = ["corpus_io.cc"],
    hdrs = ["corpus_io.h"],
    deps = [
        ":corpus",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:cord",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/thread/fiber/contrib/status_bundle",
        "@mecari//mecari:filesystem",
    ],
)

cc_library(
    name = "node_features",
    hdrs = ["node_features.h"],
    deps = [
        ":tenji_node_or_subnode_iterators",
        "//tenji:kanji_numerals",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/util/gtl:iterator_range",
        "@mecari//mecari:base_japanese_node",
        "@mecari//mecari:special_prons",
    ],
)

cc_test(
    name = "node_features_test",
    srcs = ["node_features_test.cc"],
    deps = [
        ":node_features",
        "//tenji:kanji_numerals",
        "//tenji:tenji_mecari_lattice",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
    ],
)

cc_binary(
    name = "split_corpus_train_test_main",
    srcs = ["split_corpus_train_test_main.cc"],
    deps = [
        ":corpus",
        ":corpus_io",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/flags:flag",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/random:distributions",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/base:init_google",
        "@gloop//gloop/util/status:ret_check",
        "@mecari//mecari:filesystem",
    ],
)

cc_library(
    name = "tenji_node_or_subnode_iterators",
    srcs = ["tenji_node_or_subnode_iterators.cc"],
    hdrs = ["tenji_node_or_subnode_iterators.h"],
    deps = [
        "//tenji:embedded_tenji_data",
        "//tenji:kanji_numerals",
        "//tenji:tenji_data",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
    ],
)

cc_test(
    name = "tenji_node_or_subnode_iterators_test",
    srcs = ["tenji_node_or_subnode_iterators_test.cc"],
    deps = [
        ":tenji_node_or_subnode_iterators",
        "//tenji:kanji_numerals",
        "//tenji:tenji_mecari_lattice",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@gloop//gloop/util/gtl:iterator_range",
    ],
)

cc_library(
    name = "tenji_whitespace_feature_extractor",
    srcs = ["tenji_whitespace_feature_extractor.cc"],
    hdrs = ["tenji_whitespace_feature_extractor.h"],
    deps = [
        ":code_point_features",
        ":node_features",
        "//tenji:kanji_numerals",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
    ],
)

cc_test(
    name = "tenji_whitespace_feature_extractor_test",
    srcs = ["tenji_whitespace_feature_extractor_test.cc"],
    deps = [
        ":tenji_whitespace_feature_extractor",
        "//tenji:tenji_mecari_lattice",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
    ],
)

cc_library(
    name = "candidates",
    hdrs = ["candidates.h"],
    deps = [
        "//tenji:kana_to_tenji",
        "//tenji:kanji_numerals",
        "//tenji:util",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@icu//icu4c/source/common:platform",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "candidates_test",
    srcs = ["candidates_test.cc"],
    deps = [
        ":candidates",
        "//tenji:kanji_numerals",
        "//tenji:tenji_mecari_lattice",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/types:span",
    ],
)

cc_library(
    name = "code_point_features",
    hdrs = ["code_point_features.h"],
    deps = [
        "@abseil-cpp//absl/strings:string_view",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
    ],
)

cc_test(
    name = "code_point_features_test",
    srcs = ["code_point_features_test.cc"],
    deps = [
        ":code_point_features",
        "//tenji/testing:tenji_test_main",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
    ],
)

cc_library(
    name = "tenji_whitespace_model",
    hdrs = ["tenji_whitespace_model.h"],
    deps = [
        ":tenji_whitespace_feature_extractor",
        ":tenji_whitespace_model_data_cc_fbs",
        ":tenji_whitespace_model_data_cc_fbs_transitive_deps",
        "//tenji:kanji_numerals",
        "//tenji:special_case_replacements",
        "@abseil-cpp//absl/base:core_headers",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/util/status:ret_check",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
    ],
)

cc_binary(
    name = "train_and_eval_main",
    srcs = ["train_and_eval_main.cc"],
    deps = [
        ":candidates",
        ":corpus",
        ":corpus_io",
        ":tenji_whitespace_feature_extractor",
        ":tenji_whitespace_model",
        ":tenji_whitespace_model_data_cc_fbs",
        ":tenji_whitespace_model_data_cc_fbs_transitive_deps",
        "//tenji:japanese_to_tenji",
        "//tenji:kanji_numerals",
        "//tenji:tenji_mecari_analyzer",
        "//tenji:tenji_mecari_lattice",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/container:flat_hash_set",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/flags:flag",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/base:init_google",
        "@gloop//gloop/strings:numbers",
        "@gloop//gloop/thread/fiber",
        "@gloop//gloop/thread/fiber:channel",
        "@gloop//gloop/thread/fiber:fiber-options",
        "@gloop//gloop/thread/fiber/contrib/status_bundle",
        "@gloop//gloop/util/gtl:comparator",
        "@icu//icu4c/source/common:platform",
        "@mecari//mecari:filesystem",
        "@subako_nlp//subako_nlp/flatbuffers:flatbuffers_build",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier",
        "@subako_nlp//subako_nlp/maxent:maxent_example",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
        "@subako_nlp//subako_nlp/maxent/training:maxent_trainer",
        "@subako_nlp//subako_nlp/maxent/training:train",
        "@subako_nlp//subako_nlp/maxent/training:train_eval_mode",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

flatbuffers_library(
    name = "tenji_whitespace_model_data_fbs",
    srcs = ["tenji_whitespace_model_data.fbs"],
    deps = ["@subako_nlp//subako_nlp/maxent:maxent_classifier_data_fbs"],
)

cc_lite_flatbuffers_library(
    name = "tenji_whitespace_model_data_cc_fbs",
    deps = [":tenji_whitespace_model_data_fbs"],
)

cc_library(
    name = "tenji_whitespace_model_data_cc_fbs_transitive_deps",
    tags = ["keep_dep"],
    deps = [
        ":tenji_whitespace_model_data_cc_fbs",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier_data_cc_fbs_transitive_deps",
    ],
)
