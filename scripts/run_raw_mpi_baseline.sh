#!/bin/sh
# Local raw-MPI GHZ-8 application control.  This baseline uses raw MPI for a
# descriptor broadcast and count gather; it uses no MPI-Q hybrid ranks, task
# serialization, or communicator wrappers.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
BUILD_DIR=${BUILD_DIR:-build-cmake}
OUT=${OUT:-results/raw_mpi_baseline}
REPEATS=${REPEATS:-10}
ROUNDS=${ROUNDS:-4}
SHOTS=${SHOTS:-1000000}
STRONG_TOTAL=${STRONG_TOTAL:-13860000}
MPIRUN=${MPIRUN:-mpirun}
MPI_ARGS="--bind-to core --map-by core --mca pml ob1 --mca btl self,vader"
mkdir -p "$OUT"
for mode in weak strong; do
  for w in 1 3 5 7 9; do
    n=$((w + 1))
    for r in $(seq 1 "$REPEATS"); do
      log="$OUT/${mode}_w${w}_r${r}.txt"
      if [ "$mode" = weak ]; then
        env MPIQ_SAMPLING_SHOTS="$SHOTS" MPIQ_SAMPLING_ROUNDS="$ROUNDS" \
          "$MPIRUN" -np "$n" $MPI_ARGS "$BUILD_DIR/raw_mpi_sampling" > "$log" 2>&1
      else
        env MPIQ_SAMPLING_STRONG_TOTAL="$STRONG_TOTAL" MPIQ_SAMPLING_ROUNDS="$ROUNDS" \
          "$MPIRUN" -np "$n" $MPI_ARGS "$BUILD_DIR/raw_mpi_sampling" > "$log" 2>&1
      fi
    done
  done
done
echo "raw-MPI GHZ-8 control written to $OUT"
