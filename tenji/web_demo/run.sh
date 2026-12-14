#!/bin/bash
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

set -euo pipefail

usage() {
  cat >&2 <<EOF
Usage: $0 [--port <port>] [--host <host>] [--dir <dir>]
       [--models_dir <dir>] [-- <build_args...>]
EOF
}

main() {
  local port="${PORT:-8000}" host="${HOST:-}" models_dir="${MODELS_DIR:-}"
  local custom_dir=0 out_dir="${TMPDIR:-/tmp}/tenji_web_demo" build_args=()
  if [[ -n "${OUT_DIR:-}" ]]; then
    out_dir="${OUT_DIR}"
    custom_dir=1
  fi

  while [[ $# -gt 0 ]]; do
    case "$1" in
      --port) port="${2:?--port requires an argument}"; shift 2 ;;
      --port=*) port="${1#*=}"; shift ;;
      --host) host="${2:?--host requires an argument}"; shift 2 ;;
      --host=*) host="${1#*=}"; shift ;;
      --dir) out_dir="${2:?--dir requires an argument}"; custom_dir=1; shift 2 ;;
      --dir=*) out_dir="${1#*=}"; custom_dir=1; shift ;;
      --models_dir | --models-dir) models_dir="${2:?$1 requires an argument}"; shift 2 ;;
      --models_dir=* | --models-dir=*) models_dir="${1#*=}"; shift ;;
      -h | --help) usage; exit 0 ;;
      --) shift; build_args+=("$@"); break ;;
      *) echo "Error: Unknown argument: $1" >&2; usage; exit 1 ;;
    esac
  done

  local script_dir
  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

  (( custom_dir )) || rm -rf "${out_dir}"
  local stage_cmd=(
    "${script_dir}/build_and_copy_to.sh"
    "--symlink-models"
    "${out_dir}"
  )
  if [[ -n "${models_dir}" ]]; then
    stage_cmd+=("--models_dir" "${models_dir}")
  fi
  if (( ${#build_args[@]} > 0 )); then
    stage_cmd+=("--" "${build_args[@]}")
  fi
  "${stage_cmd[@]}"

  local server_args=("-m" "http.server" "${port}" "-d" "${out_dir}")
  if [[ -n "${host}" ]]; then
    local bind_host="${host#[}"
    bind_host="${bind_host%]}"
    local display_host="${bind_host}"
    if [[ "${bind_host}" == *:* ]]; then
      display_host="[${bind_host}]"
    fi
    server_args+=("--bind" "${bind_host}")
    echo "Serving Tenji WebAssembly demo at http://${display_host}:${port}/"
    if [[ "${bind_host}" == "0.0.0.0" || "${bind_host}" == "::" ]]; then
      echo "  (For PWA Service Worker and CacheStorage, open http://localhost:${port}/)"
    elif [[ "${bind_host}" != "localhost" && "${bind_host}" != "127.0.0.1" && "${bind_host}" != "::1" ]]; then
      echo "  (For PWA Service Worker and CacheStorage, use --host localhost or forward port ${port} to localhost)"
    fi
  else
    local fqdn
    fqdn="$(hostname -f 2>/dev/null || true)"
    fqdn="${fqdn:-localhost}"
    echo "Serving Tenji WebAssembly demo at http://${fqdn}:${port}/"
    if [[ "${fqdn}" != "localhost" ]]; then
      echo "  (For PWA Service Worker and CacheStorage, open http://localhost:${port}/)"
    fi
  fi
  exec python3 "${server_args[@]}"
}

main "$@"
