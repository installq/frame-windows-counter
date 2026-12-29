#!/usr/bin/env bash
set -euo pipefail
project_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
cross_tools="${XDG_DATA_HOME:-${HOME}/.local/share}/Geode/cross-tools"
build_dir="${FWC_BUILD_DIR:-/tmp/frame-window-counter-build}"
export GEODE_SDK="${GEODE_SDK:-$(cd -- "${project_dir}/.." && pwd -P)/.geode-sdk-6.2.0}"
export SPLAT_DIR="${SPLAT_DIR:-${cross_tools}/splat}"
export HOST_ARCH=x64
export CLANG_VER="${CLANG_VER:-20}"
export LLVM_VER="${LLVM_VER:-20}"
export CPM_SOURCE_CACHE="${CPM_SOURCE_CACHE:-${HOME}/.cache/CPM}"
cmake -S "${project_dir}" -B "${build_dir}" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo \
  -DCMAKE_TOOLCHAIN_FILE="${FWC_TOOLCHAIN_FILE:-${cross_tools}/clang-msvc-sdk/clang-cl-msvc.cmake}" \
  -DGEODE_DONT_INSTALL_MODS=ON
cmake --build "${build_dir}" --parallel 4
install -m 0644 "${build_dir}/installb.frame-window-counter.geode" "${project_dir}/installb.frame-window-counter.geode"
echo "Built: ${project_dir}/installb.frame-window-counter.geode"
mods_dir="${FWC_MODS_DIR:-/mnt/d/Steam/steamapps/common/Geometry Dash/geode/mods}"
if [[ ! -d "${mods_dir}" ]]; then
  echo "Mods directory does not exist: ${mods_dir}" >&2
  exit 1
fi
install -m 0644 "${project_dir}/installb.frame-window-counter.geode" "${mods_dir}/installb.frame-window-counter.geode"
cmp --silent "${project_dir}/installb.frame-window-counter.geode" "${mods_dir}/installb.frame-window-counter.geode"
echo "Installed and verified: ${mods_dir}/installb.frame-window-counter.geode"
