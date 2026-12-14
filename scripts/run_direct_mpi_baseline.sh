#!/bin/sh
# Build and run the direct-MPI task/result sampling baseline.
#
# The baseline uses the same circuit/task/result serialization and simulator
# kernel as MPI-Q's sampling example, but raw MPI calls and a raw active
# communicator.  It isolates MPI-Q's hybrid rank/wrapper overhead.  This is a
# single-host baseline; no multi-host claim is made.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
OUT=${1:-results/direct_mpi_sampling}
MPICC=${MPICC:-mpicc}
MPIRUN=${MPIRUN:-mpirun}
BUILD=build-direct-mpi
mkdir -p "$OUT" "$BUILD"
"$MPICC" -O2 -D_GNU_SOURCE -Iinclude -Isrc \
    -o "$BUILD/direct_mpi_sampling" \
    baselines/direct_mpi_sampling.c \
    src/circuit.c src/task.c src/waveform.c src/serialize.c \
    src/sim/statevector.c src/error.c src/log.c -lpthread -lm
MPI_ARGS="--bind-to core --map-by core --mca pml ob1 --mca btl self,vader"
WORKERS=${MPIQ_DIRECT_WORKERS:-"1 3 5 7 9 11"}
DIRECT_REPEATS=${DIRECT_REPEATS:-10}
for workers in $WORKERS; do
    for repeat in $(seq 1 "$DIRECT_REPEATS"); do
        log="$OUT/direct_mpi_sampling_w${workers}_r${repeat}.txt"
        printf '%s\n' "----- direct MPI sampling: workers=$workers repeat=$repeat -----" > "$log"
        MPIQ_ACTIVE_WORKERS="$workers" \
        MPIQ_SAMPLING_SHOTS="${MPIQ_SAMPLING_SHOTS:-1000000}" \
        MPIQ_SAMPLING_ROUNDS="${MPIQ_SAMPLING_ROUNDS:-3}" \
        "$MPIRUN" -np 12 $MPI_ARGS "$BUILD/direct_mpi_sampling" >> "$log" 2>&1
    done
done
printf 'direct-MPI sampling baseline written to %s\n' "$OUT"
