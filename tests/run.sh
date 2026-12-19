#!/bin/sh
set -eu

test_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build_dir=$(mktemp -d)
trap 'rm -rf "$build_dir"' EXIT HUP INT TERM

"${CXX:-c++}" -std=c++20 -O2 -pthread "$test_dir/HoldWindowTest.cpp" -o "$build_dir/hold-window"
"${CXX:-c++}" -std=c++20 -O2 -pthread "$test_dir/ParallelWorkerPoolTest.cpp" -o "$build_dir/parallel-worker-pool"
"$build_dir/hold-window"
"$build_dir/parallel-worker-pool"
