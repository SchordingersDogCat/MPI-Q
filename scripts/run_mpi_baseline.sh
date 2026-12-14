#!/bin/sh
# Build and run the raw OpenMPI primitive baseline on one host.
#
# The baseline uses the same payloads, warm-up counts, and measurement counts
# as the MPI-Q microbenchmarks.  It is a lower-overhead reference for the MPI
# primitives, not evidence that MPI-Q is faster than OpenMPI.  The shared
# memory path is forced; no network transport is used.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
OUT=${1:-results/mpi_baseline}
MPICC=${MPICC:-mpicc}
MPIRUN=${MPIRUN:-mpirun}
BUILD=build-mpi-baseline
mkdir -p "$OUT" "$BUILD"
"$MPICC" -O2 -o "$BUILD/bench_mpi_latency" benchmarks/baseline_mpi_latency.c
"$MPICC" -O2 -o "$BUILD/bench_mpi_collectives" benchmarks/baseline_mpi_collectives.c
MPI_ARGS="--bind-to core --map-by core --mca pml ob1 --mca btl self,vader"
printf '%s\n' "----- raw OpenMPI baseline: shared-memory, 12-vCPU host -----" > "$OUT/latency_world2.txt"
"$MPIRUN" -np 2 $MPI_ARGS "$BUILD/bench_mpi_latency" >> "$OUT/latency_world2.txt" 2> "$OUT/latency_world2.stderr.txt"
for world in 4 12; do
    printf '%s\n' "----- raw OpenMPI baseline: shared-memory, world $world -----" > "$OUT/collectives_world${world}.txt"
    "$MPIRUN" -np "$world" $MPI_ARGS "$BUILD/bench_mpi_collectives" >> "$OUT/collectives_world${world}.txt" 2> "$OUT/collectives_world${world}.stderr.txt"
done
printf 'raw OpenMPI baseline written to %s\n' "$OUT"
