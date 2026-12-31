#!/usr/bin/env bash
# Dependency-free headless build.
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p build
flags=(-pthread -std=c++23 -Wall -Wextra -Wpedantic -g -Iinclude)
if [[ "${SANITIZE:-0}" == 1 ]]; then
  flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer)
fi
# Compile each shared unit once, then link the same core into each suite.
units=(
  core hardware audio io dma
  video video_objects video_demo
  instruction cpu modes bios
  debug ram_search discovery discovery_session
)
objects=()
for unit in "${units[@]}"; do
  "${CXX:-g++}" "${flags[@]}" -c "src/$unit.cpp" -o "build/$unit.o"
  objects+=("build/$unit.o")
done
for suite in core hardware audio video debug discovery bios; do
  name="${suite}_tests"
  if [[ "$suite" == core ]]; then name=retrolab_tests; fi
  "${CXX:-g++}" "${flags[@]}" "${objects[@]}" "tests/${suite}_tests.cpp" -o "build/$name"
  "build/$name"
done
"${CXX:-g++}" "${flags[@]}" "${objects[@]}" src/main.cpp -o build/retrolab
build/retrolab demo
