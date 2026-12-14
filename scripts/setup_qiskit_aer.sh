#!/bin/sh
# Create an isolated Qiskit Aer environment and install the pinned dependencies.
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
PY=${PYTHON:-python3}
VENV=${QISKIT_VENV:-"$ROOT/.venv-qiskit2"}
if [ ! -x "$VENV/bin/python" ]; then
    if ! "$PY" -m venv "$VENV" 2>/dev/null; then
        "$PY" -m pip install --user virtualenv >/dev/null
        "$PY" -m virtualenv --system-site-packages "$VENV"
    fi
fi
"$VENV/bin/pip" install --index-url "${PIP_INDEX_URL:-https://pypi.org/simple}" \
    -r "$ROOT/requirements.txt"
"$VENV/bin/python" -c 'import qiskit, qiskit_aer; print("qiskit", qiskit.__version__, "aer", qiskit_aer.__version__)'
