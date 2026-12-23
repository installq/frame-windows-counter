#!/usr/bin/env bash
set -euo pipefail
project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
test_dir="${FWC_TEST_DIR:-/tmp/fwc-core-tests}"
export CPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-${HOME}/.cache/CPM}"
cmake -S "${project_dir}" -B "${test_dir}" -G Ninja -DFWC_CORE_TESTS=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build "${test_dir}" --parallel 4
ctest --test-dir "${test_dir}" --output-on-failure
