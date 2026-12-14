#!/bin/sh
# Validate the Qiskit Aer adapter through MPI-Q's suite applications.
# This is a correctness/portability experiment, not a transport comparison.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$ROOT"
PYTHON=${MPIQ_QISKIT_PYTHON:-"$ROOT/.venv-qiskit2/bin/python"}
HELPER=${MPIQ_QISKIT_HELPER:-"$ROOT/scripts/qiskit_aer_worker.py"}
PLUGIN=${MPIQ_QISKIT_PLUGIN:-"$ROOT/build-cmake/libmpiq_qiskit_aer.so"}
OUT=${MPIQ_QISKIT_OUT:-"$ROOT/results/qiskit_aer"}
REPEATS=${MPIQ_QISKIT_REPEATS:-3}
SHOTS=${MPIQ_QISKIT_SHOTS:-100000}
mkdir -p "$OUT"
MPI_ARGS="--bind-to core --map-by core --mca pml ob1 --mca btl self,vader"
for rep in 1 2 3; do
    [ "$rep" -le "$REPEATS" ] || break
    # Keep the concurrent Qiskit helper footprint bounded: the 20/16-qubit
    # points are exercised with one worker; the 11-worker points use 12 qubits.
    for spec in "ghz:20:1" "ghz:12:11" "qaoa:12:1" "qaoa:12:11"; do
        app=${spec%%:*}; rest=${spec#*:}; qubits=${rest%%:*}; w=${rest##*:}
        if true; then
            log="$OUT/${app}_w${w}_q${qubits}_r${rep}.txt"
            printf '%s\n' "----- qiskit_aer $app qubits=$qubits workers=$w repeat=$rep -----" >"$log"
            MPIQ_CONFIG="$ROOT/configs/world12_qiskit.json" \
            MPIQ_DEVICE_PLUGIN="$PLUGIN" \
            MPIQ_QISKIT_PYTHON="$PYTHON" \
            MPIQ_QISKIT_HELPER="$HELPER" \
            MPIQ_SUITE_APP="$app" MPIQ_SUITE_QUBITS="$qubits" \
            MPIQ_SUITE_SHOTS="$SHOTS" MPIQ_SUITE_ROUNDS=1 \
            MPIQ_ACTIVE_WORKERS="$w" \
            OMPI_ALLOW_RUN_AS_ROOT=1 OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1 \
            mpirun -np 12 $MPI_ARGS build-cmake/suite_sampling >>"$log" 2>&1
        fi
    done
done
echo "Qiskit Aer suite logs: $OUT"
