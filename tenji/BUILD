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

load("@gloop//gloop/tools/build_defs/cc:cc_embed_data.bzl", "cc_embed_data")
load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@rules_license//rules:license.bzl", "license")
load("@subako_nlp//subako_nlp/bazel:flatbuffers.bzl", "cc_lite_flatbuffers_library", "flatbuffers_library")

package(
    default_applicable_licenses = ["//tenji:license"],
    default_visibility = ["//visibility:public"],
)

license(
    name = "license",
    package_name = "tenji",
)

licenses(["notice"])

exports_files([
    "LICENSE",
    "tenji_data.tsv",
])

cc_library(
    name = "embedded_tenji_data",
    srcs = ["embedded_tenji_data.cc"],
    hdrs = ["embedded_tenji_data.h"],
    deps = [
        ":tenji_data",
        ":tenji_data_cc_fbs",
        ":tenji_data_embed",
        "@abseil-cpp//absl/base:no_destructor",
        "@flatbuffers//:runtime_cc",
    ],
)

cc_library(
    name = "embedded_tenji_to_kana_data",
    srcs = ["embedded_tenji_to_kana_data.cc"],
    hdrs = ["embedded_tenji_to_kana_data.h"],
    deps = [
        ":tenji_to_kana_data",
        ":tenji_to_kana_data_cc_fbs",
        ":tenji_to_kana_data_embed",
        "@abseil-cpp//absl/base:no_destructor",
        "@abseil-cpp//absl/log:check",
        "@flatbuffers//:runtime_cc",
    ],
)

cc_library(
    name = "japanese_to_tenji",
    srcs = ["japanese_to_tenji.cc"],
    hdrs = ["japanese_to_tenji.h"],
    deps = [
        ":kana_to_tenji",
        ":kanji_numerals",
        ":special_case_replacements",
        ":util",
        "//tenji/whitespace:candidates",
        "//tenji/whitespace:tenji_whitespace_model",
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@icu//icu4c/source/common:platform",
        "@mecari//mecari:input_normalization",
        "@mecari//mecari:special_prons",
        "@mecari//mecari:util",
        "@mecari//mecari/pron_converter:pron_aligner",
        "@mecari//mecari/pron_converter:pron_aligner_data",
        "@mecari//mecari/pron_converter:pron_exceptions",
        "@re2",
        "@subako_nlp//subako_nlp/maxent:maxent_feature",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_library(
    name = "special_case_replacements",
    srcs = ["special_case_replacements.cc"],
    hdrs = ["special_case_replacements.h"],
    deps = [
        "@abseil-cpp//absl/strings:string_view",
        "@gloop//gloop/util/gtl:flat_map",
    ],
)

cc_library(
    name = "tenji_data",
    srcs = ["tenji_data.cc"],
    hdrs = ["tenji_data.h"],
    deps = [
        ":tenji_data_cc_fbs",
        "@abseil-cpp//absl/base:core_headers",
        "@abseil-cpp//absl/log",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/status:ret_check",
        "@subako_nlp//subako_nlp/hamlex:list_offsets",
        "@subako_nlp//subako_nlp/hamlex:trie",
        "@subako_nlp//subako_nlp/hamlex:trie_map",
    ],
)

flatbuffers_library(
    name = "tenji_data_fbs",
    srcs = ["tenji_data.fbs"],
)

cc_lite_flatbuffers_library(
    name = "tenji_data_cc_fbs",
    deps = [":tenji_data_fbs"],
)

flatbuffers_library(
    name = "tenji_to_kana_data_fbs",
    srcs = ["tenji_to_kana_data.fbs"],
)

cc_lite_flatbuffers_library(
    name = "tenji_to_kana_data_cc_fbs",
    deps = [":tenji_to_kana_data_fbs"],
)

cc_library(
    name = "tenji_tsv_reader",
    srcs = ["tenji_tsv_reader.cc"],
    hdrs = ["tenji_tsv_reader.h"],
    deps = [
        ":tenji_data",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@mecari//mecari:filesystem",
    ],
)

cc_library(
    name = "tenji_to_kana_data",
    srcs = ["tenji_to_kana_data.cc"],
    hdrs = ["tenji_to_kana_data.h"],
    deps = [
        ":tenji_to_kana_data_cc_fbs",
        "@abseil-cpp//absl/base:core_headers",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/util/status:ret_check",
        "@subako_nlp//subako_nlp/hamlex:list_offsets",
        "@subako_nlp//subako_nlp/hamlex:trie",
        "@subako_nlp//subako_nlp/hamlex:trie_map",
    ],
)

cc_binary(
    name = "build_tenji_data_main",
    srcs = ["build_tenji_data_main.cc"],
    deps = [
        ":tenji_data_cc_fbs",
        ":tenji_tsv_reader",
        "@abseil-cpp//absl/flags:flag",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_builder",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/strings:string_view",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/base:init_google",
        "@gloop//gloop/util/status:ret_check",
        "@mecari//mecari:filesystem",
        "@subako_nlp//subako_nlp/hamlex/builder:list_offsets_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
    ],
)

cc_binary(
    name = "build_tenji_to_kana_data_main",
    srcs = ["build_tenji_to_kana_data_main.cc"],
    deps = [
        ":tenji_data",
        ":tenji_to_kana_data_cc_fbs",
        ":tenji_tsv_reader",
        "@abseil-cpp//absl/flags:flag",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/strings:string_view",
        "@flatbuffers//:runtime_cc",
        "@gloop//gloop/base:init_google",
        "@mecari//mecari:filesystem",
        "@subako_nlp//subako_nlp/hamlex/builder:list_offsets_builder",
        "@subako_nlp//subako_nlp/hamlex/builder:trie_builder",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

genrule(
    name = "tenji_data_bin",
    srcs = ["tenji_data.tsv"],
    outs = ["tenji_data.bin"],
    cmd = "$(execpath :build_tenji_data_main) --input='$<' --output='$@'",
    message = "Building Tenji data...",
    tools = [":build_tenji_data_main"],
)

cc_embed_data(
    name = "tenji_data_embed",
    srcs = [":tenji_data_bin"],
    outs = [
        "tenji_data_embed.cc",
        "tenji_data_embed.h",
        "tenji_data_embed_data.o",
    ],
    embedopts = ["--namespace=tenji"],
)

genrule(
    name = "tenji_to_kana_data_bin",
    srcs = ["tenji_data.tsv"],
    outs = ["tenji_to_kana_data.bin"],
    cmd = "$(execpath :build_tenji_to_kana_data_main) --input='$<' --output='$@'",
    message = "Building Tenji to Kana data...",
    tools = [":build_tenji_to_kana_data_main"],
)

cc_embed_data(
    name = "tenji_to_kana_data_embed",
    srcs = [":tenji_to_kana_data_bin"],
    outs = [
        "tenji_to_kana_data_embed.cc",
        "tenji_to_kana_data_embed.h",
        "tenji_to_kana_data_embed_data.o",
    ],
    embedopts = ["--namespace=tenji"],
)

cc_library(
    name = "japanese_to_tenji_converter",
    hdrs = ["japanese_to_tenji_converter.h"],
    deps = [
        ":japanese_to_tenji",
        ":tenji_mecari_analyzer",
        "//tenji/whitespace:tenji_whitespace_model",
        "//tenji/whitespace:tenji_whitespace_model_data_cc_fbs",
        "//tenji/whitespace:tenji_whitespace_model_data_cc_fbs_transitive_deps",
        "@abseil-cpp//absl/base:core_headers",
        "@abseil-cpp//absl/base:nullability",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@flatbuffers//:runtime_cc",
        "@icu//icu4c/source/common:platform",
        "@mecari//mecari/pron_converter:pron_aligner_data",
        "@mecari//mecari/pron_converter:pron_aligner_data_cc_fbs",
    ],
)

cc_library(
    name = "kanji_numerals",
    srcs = ["kanji_numerals.cc"],
    hdrs = ["kanji_numerals.h"],
    deps = [
        "@abseil-cpp//absl/container:inlined_vector",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@mecari//mecari/semiotic:japanese_semiotic_type",
        "@subako_nlp//subako_nlp/unicode:unicode_string",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "kanji_numerals_test",
    srcs = ["kanji_numerals_test.cc"],
    deps = [
        ":kanji_numerals",
        ":tenji_mecari_lattice",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/strings:string_view",
        "@mecari//mecari/semiotic:japanese_semiotic_type",
    ],
)

cc_library(
    name = "kana_to_tenji",
    srcs = ["kana_to_tenji.cc"],
    hdrs = ["kana_to_tenji.h"],
    deps = [
        ":embedded_tenji_data",
        ":tenji_data",
        ":util",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@gloop//gloop/util/status:ret_check",
        "@icu//icu4c/source/common:platform",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "kana_to_tenji_test",
    srcs = ["kana_to_tenji_test.cc"],
    deps = [
        ":kana_to_tenji",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@icu//icu4c/source/common:platform",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
    ],
)

cc_library(
    name = "tenji_mecari_lattice",
    hdrs = ["tenji_mecari_lattice.h"],
    deps = ["@mecari//mecari:japanese_lattice_mecari_pron_only"],
)

cc_library(
    name = "tenji_mecari_analyzer",
    hdrs = ["tenji_mecari_analyzer.h"],
    deps = [
        ":tenji_mecari_lattice",
        "@mecari//mecari:japanese_analyzer_linear_pron_only",
    ],
)

cc_library(
    name = "util",
    srcs = ["util.cc"],
    hdrs = ["util.h"],
    deps = [
        "@abseil-cpp//absl/strings:string_view",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_library(
    name = "tenji_to_kana",
    srcs = ["tenji_to_kana.cc"],
    hdrs = ["tenji_to_kana.h"],
    deps = [
        ":embedded_tenji_to_kana_data",
        ":tenji_to_kana_data",
        ":util",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@icu//icu4c/source/common:platform",
        "@subako_nlp//subako_nlp/unicode:utf8_decode",
    ],
)

cc_test(
    name = "tenji_to_kana_test",
    srcs = ["tenji_to_kana_test.cc"],
    deps = [
        ":tenji_to_kana",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@icu//icu4c/source/common:platform",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
    ],
)
