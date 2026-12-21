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

load("@emsdk//emscripten_toolchain:wasm_rules.bzl", "wasm_cc_binary")
load("@mecari//mecari/bazel:icu_wasm_data.bzl", "build_icu_wasm_data")
load("@rules_cc//cc:cc_binary.bzl", "cc_binary")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("@rules_cc//cc:cc_test.bzl", "cc_test")
load("@subako_nlp//subako_nlp/bazel:js.bzl", "js_binary", "js_test_suite")
load(
    "@subako_nlp//subako_nlp/bazel:ts.bzl",
    "ts_library",
)

package(
    default_applicable_licenses = ["//tenji:license"],
    default_visibility = ["//visibility:public"],
)

exports_files([
    "apple-touch-icon.png",
    "icon-192.png",
    "icon-512.png",
    "icon-maskable-512.png",
    "icon.svg",
    "index.css",
    "index.html",
    "manifest.webmanifest",
])

cc_library(
    name = "tenji_web_demo_core",
    srcs = ["tenji_web_demo_core.cc"],
    hdrs = ["tenji_web_demo_core.h"],
    deps = [
        "//tenji:japanese_to_tenji",
        "//tenji:kana_to_tenji",
        "//tenji:tenji_mecari_analyzer",
        "//tenji:tenji_mecari_lattice",
        "//tenji:tenji_to_kana",
        "//tenji/whitespace:tenji_whitespace_model",
        "//tenji/whitespace:tenji_whitespace_model_data_cc_fbs",
        "//tenji/whitespace:tenji_whitespace_model_data_cc_fbs_transitive_deps",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_macros",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings",
        "@abseil-cpp//absl/strings:string_view",
        "@abseil-cpp//absl/types:span",
        "@flatbuffers//:runtime_cc",
        "@icu//icu4c/source/common:platform",
        "@mecari//mecari:analyzer_diagnostics",
        "@mecari//mecari:japanese_feature_extractor_cc_fbs",
        "@mecari//mecari:japanese_lattice_populator_cc_fbs",
        "@mecari//mecari:japanese_model_linear_pron_only_cc_fbs",
        "@mecari//mecari:lattice_viz",
        "@mecari//mecari:pron_type",
        "@mecari//mecari:util",
        "@mecari//mecari/pron_converter:pron_aligner_data",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier_data_cc_fbs",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier_data_cc_fbs_transitive_deps",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
        "@xz//:lzma",
    ],
)

cc_test(
    name = "tenji_web_demo_core_test",
    srcs = ["tenji_web_demo_core_test.cc"],
    data = [
    ],
    deps = [
        ":tenji_web_demo_core",
        "//tenji/testing:tenji_test_main",
        "//tenji/whitespace:tenji_whitespace_model_data_cc_fbs",
        "//tenji/whitespace:tenji_whitespace_model_data_cc_fbs_transitive_deps",
        "@abseil-cpp//absl/algorithm:container",
        "@abseil-cpp//absl/log:check",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:status_matchers",
        "@abseil-cpp//absl/strings:string_view",
        "@flatbuffers",
        "@gloop//gloop/util/coding/elias_fano:coding",
        "@gloop//gloop/util/coding/elias_fano:options",
        "@icu//icu4c/source/common:platform",
        "@mecari//mecari:japanese_model_linear_pron_only_cc_fbs",
        "@mecari//mecari/pron_converter:pron_aligner_data",
        "@mecari//mecari/pron_converter:pron_aligner_data_cc_fbs",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier_data_cc_fbs",
        "@subako_nlp//subako_nlp/maxent:maxent_classifier_data_cc_fbs_transitive_deps",
        "@subako_nlp//subako_nlp/unicode:icu_edits",
        "@xz//:lzma",
    ],
)

build_icu_wasm_data(
    name = "tenji_icu_wasm_data",
    out = "tenji_icu_wasm_data.h",
    icu_deps = ["@icu//icu4c/source/common:platform"],
)

cc_library(
    name = "wasm_icu_init",
    srcs = [
        "wasm_icu_init.cc",
        ":tenji_icu_wasm_data.h",
    ],
    hdrs = ["wasm_icu_init.h"],
    copts = [
        "-DTENJI_EMBED_WASM_ICU_DATA=1",
    ],
    deps = [
        ":tenji_web_demo_core",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@icu//icu4c/source/common:platform",
    ],
)

cc_test(
    name = "icu_wasm_data_slice_test",
    srcs = ["icu_wasm_data_slice_test.cc"],
    copts = [
        "-DTENJI_EMBED_WASM_ICU_DATA=1",
    ],
    deps = [
        ":tenji_web_demo_core",
        ":wasm_icu_init",
        "//tenji:japanese_to_tenji",
        "//tenji/testing:tenji_test_main",
        "@abseil-cpp//absl/status:status_matchers",
        "@icu//icu4c/source/common:platform",
        "@mecari//mecari/foreign_script:japanese_transliterator",
    ],
)

cc_binary(
    name = "tenji_wasm_wrapper",
    srcs = [
        "tenji_wasm_wrapper.cc",
    ],
    linkopts = [
        "--bind",
        "-fexceptions",
        "-sMODULARIZE=1",
        "-sEXPORT_NAME=loadTenjiWasm",
        "-sEMBIND_STD_STRING_IS_UTF8=1",
        "-sINITIAL_MEMORY=67108864",
        "-sALLOW_MEMORY_GROWTH=1",
        "-sEXPORTED_RUNTIME_METHODS=HEAPU8",
    ],
    tags = [
        "manual",
        "nobuilder",
        "notap",
    ],
    deps = [
        ":tenji_web_demo_core",
        ":wasm_icu_init",
        "@abseil-cpp//absl/status",
        "@abseil-cpp//absl/status:statusor",
        "@abseil-cpp//absl/strings:string_view",
        "@icu//icu4c/source/common:platform",
    ],
)

wasm_cc_binary(
    name = "tenji_wasm",
    cc_target = ":tenji_wasm_wrapper",
    tags = [
        "manual",
        "nobuilder",
        "notap",
    ],
)

ts_library(
    name = "mode_input_state",
    srcs = ["mode_input_state.ts"],
)

ts_library(
    name = "mode_input_state_test_lib",
    testonly = True,
    srcs = ["mode_input_state_test.ts"],
    deps = [
        ":mode_input_state",
    ],
)

js_test_suite(
    name = "mode_input_state_test",
    entry_point = "mode_input_state_test.ts",
    test_lib = ":mode_input_state_test_lib",
)

ts_library(
    name = "tenji_alignment",
    srcs = ["tenji_alignment.ts"],
)

ts_library(
    name = "tenji_alignment_test_lib",
    testonly = True,
    srcs = ["tenji_alignment_test.ts"],
    deps = [
        ":tenji_alignment",
    ],
)

js_test_suite(
    name = "tenji_alignment_test",
    entry_point = "tenji_alignment_test.ts",
    test_lib = ":tenji_alignment_test_lib",
)

ts_library(
    name = "index_ts",
    srcs = ["index.ts"],
    deps = [
        ":mode_input_state",
        ":tenji_alignment",
        "@subako_nlp//subako_nlp/text_lattice/webcomponents/subako_nlp_text_lattice",
    ],
)

js_binary(
    name = "index_js",
    entry_point = "index.ts",
    deps = [
        ":index_ts",
    ],
)

ts_library(
    name = "sw_ts",
    srcs = ["sw.ts"],
)

js_binary(
    name = "sw_js",
    entry_point = "sw.ts",
    deps = [
        ":sw_ts",
    ],
)
