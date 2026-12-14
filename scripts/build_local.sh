#!/bin/sh
# Build MPI-Q with the system MPI compiler and CMake/Ninja.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
BUILD_DIR=${1:-build-cmake}
export PATH="$HOME/.local/bin:$PATH"
CMAKE_BIN=${CMAKE:-cmake}
MPICC_BIN=${MPICC:-mpicc}
"$CMAKE_BIN" -S "$ROOT" -B "$ROOT/$BUILD_DIR" -G Ninja \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_C_COMPILER="$MPICC_BIN" \
    -DMPIQ_BUILD_TESTS=ON \
    -DMPIQ_BUILD_EXAMPLES=ON
"$CMAKE_BIN" --build "$ROOT/$BUILD_DIR" -j 4
