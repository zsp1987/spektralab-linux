#!/usr/bin/env bash
# build-linux-qt.sh -- build the native Linux Qt Quick app (SpektraLabQt)
# with the Vulkan C++ engine.
#
#   ./build-linux-qt.sh [--test] [--no-deps] [--fresh]
set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
deps="$repo/build/deps"
build="${SPEKTRALAB_QT_BUILD_DIR:-$repo/build/linux-qt}"

run_tests=0
fetch=1
fresh=0
for arg in "$@"; do
  case "$arg" in
    --test) run_tests=1 ;;
    --no-deps) fetch=0 ;;
    --fresh) fresh=1 ;;
    *) echo "usage: $0 [--test] [--no-deps] [--fresh]" >&2; exit 2 ;;
  esac
done

if [[ $fetch == 1 ]]; then
  "$repo/engine/setup-deps.sh" "$deps" >/dev/null
fi

# Prefer local pinned CMake 3.31.6 (CMake 4.x rejects cmake_minimum_required
# without a version range).
cmake_bin=""
if [[ -x "$deps/cmake-3.31.6-linux-x86_64/bin/cmake" ]]; then
  cmake_bin="$deps/cmake-3.31.6-linux-x86_64/bin/cmake"
elif command -v cmake >/dev/null 2>&1; then
  cmake_ver="$(cmake --version | head -n 1 | awk '{print $3}')"
  if [[ "${cmake_ver%%.*}" -lt 4 ]]; then
    cmake_bin="$(command -v cmake)"
  fi
fi

if [[ -z "$cmake_bin" ]]; then
  echo "Downloading CMake 3.31.6 into $deps..." >&2
  mkdir -p "$deps"
  cmake_tgz="$deps/cmake-3.31.6-linux-x86_64.tar.gz"
  curl -fsSL -o "$cmake_tgz.partial" \
    "https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-linux-x86_64.tar.gz"
  mv "$cmake_tgz.partial" "$cmake_tgz"
  tar -xzf "$cmake_tgz" -C "$deps"
  cmake_bin="$deps/cmake-3.31.6-linux-x86_64/bin/cmake"
fi

ctest_bin="$(dirname "$cmake_bin")/ctest"

generator_args=()
if [[ -x "$deps/ninja/ninja" ]]; then
  generator_args=(-G Ninja "-DCMAKE_MAKE_PROGRAM=$deps/ninja/ninja")
elif command -v ninja >/dev/null 2>&1; then
  generator_args=(-G Ninja)
else
  generator_args=(-G "Unix Makefiles")
fi

if [[ $fresh == 1 ]]; then
  rm -rf "$build"
fi

"$cmake_bin" -S "$repo/windows_UI" -B "$build" "${generator_args[@]}" \
  -DSPEKTRALAB_SOURCE_ROOT="$repo" \
  -DCMAKE_BUILD_TYPE=Release \
  -DSPEKTRALAB_REQUIRE_VULKAN=ON \
  -DBUILD_TESTING=ON

"$cmake_bin" --build "$build" --parallel

if [[ $run_tests == 1 ]]; then
  "$ctest_bin" --test-dir "$build" --output-on-failure
fi

echo "Built Qt binary: $build/app/SpektraLabQt"
