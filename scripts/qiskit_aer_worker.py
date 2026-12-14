#!/usr/bin/env python3
"""Length-delimited JSON worker for the optional Qiskit Aer simulator adapter.

Reads one JSON request per line from stdin and writes one JSON response per
line to stdout.  The C adapter launches this process once per quantum worker;
no state is shared between requests.
"""
from __future__ import annotations

import json
import math
import os
import sys

try:
    from qiskit import QuantumCircuit
    from qiskit.quantum_info import SparsePauliOp, Statevector
    from qiskit_aer import AerSimulator
except Exception as exc:  # pragma: no cover - reported to the C adapter
    print(json.dumps({"status": -1, "error": f"qiskit import failed: {exc}"}),
          flush=True)
    raise SystemExit(1)


def add_gate(qc: QuantumCircuit, gate: dict) -> None:
    kind = gate.get("type")
    t = int(gate.get("target", 0))
    c = int(gate.get("control", 0))
    p = float(gate.get("param", 0.0))
    if kind == "h": qc.h(t)
    elif kind == "x": qc.x(t)
    elif kind == "y": qc.y(t)
    elif kind == "z": qc.z(t)
    elif kind == "s": qc.s(t)
    elif kind == "t": qc.t(t)
    elif kind == "rx": qc.rx(p, t)
    elif kind == "ry": qc.ry(p, t)
    elif kind == "rz": qc.rz(p, t)
    elif kind == "cnot": qc.cx(c, t)
    elif kind == "cz": qc.cz(c, t)
    elif kind == "swap": qc.swap(c, t)
    elif kind == "measure": pass
    else: raise ValueError(f"unsupported gate: {kind}")


def bitstring_to_int(bits: str, n: int) -> int:
    """Qiskit prints q[n-1]..q[0]; MPI-Q stores q0 in the low bit."""
    bits = bits.replace(" ", "")
    if len(bits) < n:
        bits = bits.zfill(n)
    # Qiskit already prints q[n-1]..q[0]; MPI-Q uses q0 as the low bit.
    return int(bits, 2)


def respond(request: dict) -> dict:
    n = int(request["n_qubits"])
    shots = int(request.get("shots", 0))
    gates = request.get("gates", [])
    terms = request.get("pauli_terms", [])
    qc = QuantumCircuit(n)
    for gate in gates:
        add_gate(qc, gate)

    expectations = []
    if terms:
        state = Statevector.from_instruction(qc)
        for term in terms:
            # MPI-Q strings are indexed q0..q[n-1]; Qiskit labels use the
            # reverse display order.
            pauli = str(term["pauli"])[::-1]
            op = SparsePauliOp.from_list([(pauli, 1.0)])
            value = state.expectation_value(op)
            expectations.append(float(value.real))

    counts = []
    if shots > 0:
        measured = qc.copy()
        measured.measure_all()
        seed = int(request.get("seed", 0))
        sim = AerSimulator(method="statevector", seed_simulator=seed or None)
        result = sim.run(measured, shots=shots).result()
        raw = result.get_counts(measured)
        for bits, count in raw.items():
            counts.append([bitstring_to_int(bits, n), int(count)])
        counts.sort(key=lambda item: item[0])

    return {
        "status": 0,
        "task_id": int(request.get("task_id", 0)),
        "n_qubits": n,
        "n_shots": sum(c[1] for c in counts),
        "counts": counts,
        "expectations": expectations,
    }


def main() -> int:
    print(json.dumps({"status": 0, "ready": True}), flush=True)
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            req = json.loads(line)
            if req.get("cmd") == "quit":
                break
            out = respond(req)
        except Exception as exc:  # report errors through the protocol
            out = {"status": -1, "error": str(exc)}
        print(json.dumps(out, separators=(",", ":")), flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
