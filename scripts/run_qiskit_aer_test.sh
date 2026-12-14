#!/bin/sh
# Run the optional Qiskit Aer adapter test.  Set MPIQ_QISKIT_PYTHON to the
# Python interpreter that has qiskit and qiskit-aer installed.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
PYTHON=${MPIQ_QISKIT_PYTHON:-"$ROOT/.venv-qiskit2/bin/python"}
HELPER=${MPIQ_QISKIT_HELPER:-"$ROOT/scripts/qiskit_aer_worker.py"}
PLUGIN=${MPIQ_QISKIT_PLUGIN:-"$ROOT/build-cmake/libmpiq_qiskit_aer.so"}
cd "$ROOT"
MPIQ_CONFIG="$ROOT/configs/world2_qiskit.json" \
MPIQ_DEVICE_PLUGIN="$PLUGIN" \
MPIQ_QISKIT_PYTHON="$PYTHON" \
MPIQ_QISKIT_HELPER="$HELPER" \
OMPI_ALLOW_RUN_AS_ROOT=1 OMPI_ALLOW_RUN_AS_ROOT_CONFIRM=1 \
mpirun -np 2 --bind-to core --map-by core \
  --mca pml ob1 --mca btl self,vader "$ROOT/build-cmake/test_qiskit_aer"
