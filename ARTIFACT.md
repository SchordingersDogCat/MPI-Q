# MPI-Q artifact (version 3.2.0)

This artifact accompanies the SPE manuscript "MPI-Q: An MPI-Based Runtime for
In-Job Classical–Quantum Workloads".  It contains the implementation, the
controlled single-host evaluation, and the multi-host TCP deployment check.

## Contents

- `src/`, `include/` — C11 runtime, participant table, hybrid operations,
  serialization, simulator, mock device, and backend HAL.
- `tests/` — eighteen tests covering lifetimes, serialization, execution,
  communication, split/groups, backends, embedding/attach, and active
  communicators.
- `examples/`, `benchmarks/`, `baselines/` — applications, microbenchmarks, raw
  OpenMPI primitives, and the direct-MPI sampling baseline.
- `configs/world*_hybrid.json` — participant configurations for world sizes
  2..12 used by standard scaling.
- `scripts/run_standard_scaling.sh` — standard weak/strong scaling.
- `scripts/run_standard_suite.sh` — four-application suite at n=2, 4, 6, 8, and 10
  (1, 3, 5, 7, and 9 workers), ten repeats.
- `scripts/run_raw_mpi_baseline.sh` — local raw-MPI GHZ-8 application control.
- `ENVIRONMENT.md` — tested OS, toolchain, MPI, Python, and package versions.
- `requirements-system.txt` — Ubuntu apt package list for the build/toolchain.
- `requirements.txt` — pinned Python dependencies for evaluation, figures, and
  the optional Qiskit Aer adapter.
- `docs/MULTIHOST.md` — TCP deployment runbook for two to four VMs.
- `results/` — raw logs, summaries, and analysis scripts for the SPE evaluation.
- `evaluation/figures/` — archived vector Figures 1–2, Nature-style scripts for
  Figures 3–5, figure source data, and the editable Figure 2 PowerPoint source.

## Reproduction

```sh
./scripts/build_local.sh build-cmake
ctest --test-dir build-cmake --output-on-failure
./scripts/run_standard_scaling.sh
./scripts/run_standard_suite.sh
```

The multi-host check requires two to four nodes, passwordless SSH, and the same
repository path on each node; see `docs/MULTIHOST.md`.

## Scope

- Controlled results: one 12-vCPU host, OpenMPI 4.1.2 shared memory.
- Deployment check: two/three/four Ubuntu 22.04 VMs, 8 vCPU/15 GiB each, TCP.
- No physical QPU, InfiniBand/UCX, congestion/failure injection, or external
  integration case is claimed.
- The code-size/minimal experiment and the occupancy-controlled protocol from
  the earlier JSS-oriented artifact are not part of version 3.2.0.
