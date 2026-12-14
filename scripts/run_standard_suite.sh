#!/bin/sh
# Four-application composition on one 12-vCPU host, standard world sizes.
# The default suite covers 1, 3, 5, 7, and 9 workers (N=2, 4, 6, 8, 10); the
# multi-host deployment check uses the 12-rank/w=11 data and is not duplicated here.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
REPEATS=${REPEATS:-10}
TIMEOUT=${TIMEOUT:-300}
TOTAL_SHOTS=${TOTAL_SHOTS:-13860000}
OUT=${OUT:-results/standard_suite}
BUILD_DIR=${BUILD_DIR:-build-cmake}
WORKERS=${WORKERS:-"1 3 5 7 9"}
MPIRUN=${MPIRUN:-mpirun}
MPI_ARGS="--bind-to core --map-by core --mca pml ob1 --mca btl self,vader"
mkdir -p "$OUT"
for w in $WORKERS; do
  n=$((w+1))
  for r in $(seq 1 "$REPEATS"); do
    for app in ghz bv qaoa; do
      case "$app" in ghz) q=20;; bv) q=16;; qaoa) q=12;; esac
      log="$OUT/${app}_w${w}_r${r}.txt"
      env MPIQ_CONFIG="$PWD/configs/world${n}_hybrid.json" \
          MPIQ_ACTIVE_WORKERS="$w" \
          MPIQ_SUITE_APP="$app" MPIQ_SUITE_QUBITS="$q" \
          MPIQ_SUITE_TOTAL_SHOTS="$TOTAL_SHOTS" MPIQ_SUITE_ROUNDS=1 \
          timeout "$TIMEOUT" "$MPIRUN" -np "$n" $MPI_ARGS "$BUILD_DIR/suite_sampling" > "$log" 2>&1
      grep -q "suite correctness" "$log" || { echo "missing correctness in $log" >&2; exit 1; }
      echo "n=$n w=$w app=$app r=$r done"
    done
    log="$OUT/vqe_w${w}_r${r}.txt"
    env MPIQ_CONFIG="$PWD/configs/world${n}_hybrid.json" MPIQ_ACTIVE_WORKERS="$w" \
        timeout "$TIMEOUT" "$MPIRUN" -np "$n" $MPI_ARGS "$BUILD_DIR/suite_vqe" > "$log" 2>&1
    grep -q "suite vqe correctness" "$log" || { echo "missing vqe correctness in $log" >&2; exit 1; }
    echo "n=$n w=$w app=vqe r=$r done"
  done
done
echo "standard suite written to $OUT"
