#!/usr/bin/env bash
# Builds and tests ForgeAlloc: plain, AddressSanitizer+UBSan, ThreadSanitizer. Then runs the benchmark.
set -euo pipefail
cd "$(dirname "$0")/.."

run_cfg() {  # name, build type, sanitizer
  echo "=============== $1 ==============="
  cmake -S . -B "build-$1" -DCMAKE_BUILD_TYPE="$2" -DSANITIZER="$3" -DFORGEALLOC_BUILD_BENCH=OFF >/dev/null
  cmake --build "build-$1" -j >/dev/null
  ctest --test-dir "build-$1" --output-on-failure
}

run_cfg plain RelWithDebInfo ""
run_cfg asan  RelWithDebInfo "address,undefined"
run_cfg tsan  RelWithDebInfo "thread"

echo "=============== benchmark ==============="
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build-release -j >/dev/null
./build-release/ff_bench | tee bench_results.csv
