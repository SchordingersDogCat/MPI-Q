#!/bin/sh
# Standard weak/strong scaling on one 12-vCPU host, OpenMPI shared memory.
# World size n = 2..12; rank 0 is the controller, ranks 1..n-1 are all active
# quantum workers (no idle shadow ranks).  One process per vCPU.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
REPEATS=${REPEATS:-10}
ROUNDS=${ROUNDS:-4}
SHOTS=${SHOTS:-1000000}
STRONG_TOTAL=${STRONG_TOTAL:-13860000}
QUBITS=${QUBITS:-8}
OUT=${OUT:-results/standard_scaling}
MPIRUN=${MPIRUN:-mpirun}
MPI_ARGS="--bind-to core --map-by core --mca pml ob1 --mca btl self,vader"
mkdir -p "$OUT"
{
  echo "scope: single host, shared memory, one rank per core"
  echo "timestamp_utc: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "hostname: $(hostname)"
  echo "nproc: $(nproc)"
  echo "cpu_model: $(awk -F': ' '/model name/ {print $2; exit}' /proc/cpuinfo)"
  echo "kernel: $(uname -srm)"
  echo "mpirun: $($MPIRUN --version 2>/dev/null | head -2 | tr '\n' ' ')"
  echo "mpicc: $(mpicc --version 2>/dev/null | head -1)"
  echo "repeats: $REPEATS"
  echo "rounds_per_run: $ROUNDS (rounds 1..$((ROUNDS-1)) used as steady state)"
  echo "qubits: $QUBITS"
echo "weak_terminal_samples_per_worker: $SHOTS"
  echo "strong_total_shots: $STRONG_TOTAL"
  echo "transport: self,vader (shared memory)"
} > "$OUT/system.txt"

for mode in weak strong; do
  rep=1
  while [ "$rep" -le "$REPEATS" ]; do
    if [ $((rep % 2)) -eq 1 ]; then
      WORLDS="2 3 4 5 6 7 8 9 10 11 12"
    else
      WORLDS="12 11 10 9 8 7 6 5 4 3 2"
    fi
    for n in $WORLDS; do
      w=$((n - 1))
      log="$OUT/${mode}_w${n}_r${rep}.txt"
      if [ "$mode" = "weak" ]; then
        env MPIQ_CONFIG="$PWD/configs/world${n}_hybrid.json" \
            MPIQ_ACTIVE_WORKERS="$w" \
            MPIQ_SAMPLING_QUBITS="$QUBITS" \
            MPIQ_SAMPLING_SHOTS="$SHOTS" \
            MPIQ_SAMPLING_ROUNDS="$ROUNDS" \
            "$MPIRUN" -np "$n" $MPI_ARGS ./build-cmake/sampling > "$log" 2>&1
      else
        env MPIQ_CONFIG="$PWD/configs/world${n}_hybrid.json" \
            MPIQ_ACTIVE_WORKERS="$w" \
            MPIQ_SAMPLING_QUBITS="$QUBITS" \
            MPIQ_SAMPLING_STRONG_TOTAL="$STRONG_TOTAL" \
            MPIQ_SAMPLING_ROUNDS="$ROUNDS" \
            "$MPIRUN" -np "$n" $MPI_ARGS ./build-cmake/sampling > "$log" 2>&1
      fi
      if ! grep -q "sampling round" "$log"; then
        echo "error: no sampling round in $log" >&2
        exit 1
      fi
      grep "sampling round" "$log" | grep -q "ghz_counts=pass" || {
        echo "error: correctness failure in $log" >&2
        exit 1
      }
    done
    echo "$mode repeat $rep/$REPEATS done"
    rep=$((rep + 1))
  done
done
echo "standard scaling written to $OUT"
