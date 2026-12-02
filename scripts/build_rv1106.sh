#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
: "${RVP_TOOLCHAIN_PREFIX:?Set the absolute ARMv7/uClibc compiler prefix, ending in '-'}"
: "${RVP_RKNN_LIBRARY:?Set the absolute target SDK librknnmrt.so path}"
cmake -S "$ROOT" -B "$ROOT/build/rv1106" \
    -DCMAKE_TOOLCHAIN_FILE="$ROOT/cmake/rv1106-toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DRVP_BUILD_RV1106=ON -DRVP_BUILD_TESTS=OFF \
    -DRVP_RKNN_LIBRARY="$RVP_RKNN_LIBRARY" \
    -DRVP_RKNN_INCLUDE_DIR="${RVP_RKNN_INCLUDE_DIR:-$ROOT/third_party/rknn}"
cmake --build "$ROOT/build/rv1106" --parallel "${RVP_JOBS:-2}"
