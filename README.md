# MPI-Q (version 3.2.0)

MPI-Q is an MPI-based hybrid programming model for classical--quantum
applications.  It lets classical controllers and quantum workers share one MPI
communicator, address each other through hybrid ranks (qranks), exchange
task/result payloads, and keep classical controller execution on the CPU while
selecting a simulator (statevector or Qiskit Aer), a mock device, or a
device-plugin adapter through the backend HAL without changing the application
structure.

MPI-Q does **not** implement a network transport or a new MPI implementation.
MPI executes every message and collective; MPI-Q adds a thin layer for
participant tables, stable qranks, task/result serialization, hybrid
collectives, and two MPI lifetimes.

## Highlights

- **Hybrid participants.** Classical controllers and quantum workers share a
  communicator; quantum participants have stable qranks independent of MPI rank
  or device address.
- **Two MPI lifetimes.** `MPIQ_Init` can own the MPI lifetime for standalone
  programs; `MPIQ_Init_mpi(MPI_Comm)` embeds MPI-Q in caller-owned MPI and never
  finalizes MPI.
- **Hybrid operations.** Point-to-point, nonblocking, collectives, split, and
  groups accept hybrid ranks.
- **Backend-neutral work.** Tasks carry a portable circuit or device-native
  waveform; results carry counts and/or expectations.  The CPU is the classical
  controller's resource and is not an `MPIQ_BackendOps` backend.
- **Reproducible evaluation.** Standard weak/strong scaling, a four-application
  suite, and a two-/three-/four-VM TCP deployment check are in `results/`.

## Quick start

### Requirements

Core build: Linux x86-64, GCC 11.4.0, CMake 3.22.1 (minimum 3.16), Ninja
1.10.1, and OpenMPI 4.1.2.  On Ubuntu 22.04:

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build \
  openmpi-bin libopenmpi-dev python3 python3-venv
```

The complete tested version matrix is in [`ENVIRONMENT.md`](ENVIRONMENT.md);
the matching apt package list is in
[`requirements-system.txt`](requirements-system.txt).

Evaluation and optional Qiskit scripts: Python >= 3.10 with NumPy,
Matplotlib, Qiskit, and Qiskit Aer.  Create an isolated environment and
install the tested requirements:

```sh
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install --upgrade pip
python3 -m pip install -r requirements.txt
```

The Qiskit Aer adapter is optional but is included in `requirements.txt` so
one installation covers every path.  A separate pinned environment can also
be created with:

```sh
./scripts/setup_qiskit_aer.sh
```

The C runtime, examples, benchmarks, and CTest suite do not require Python
packages.

### Build and test

```sh
./scripts/build_local.sh build-cmake
ctest --test-dir build-cmake --output-on-failure
```

## Evaluation assets

- `scripts/run_standard_scaling.sh` — standard weak/strong scaling on one
  12-vCPU host (world sizes 2..12, all quantum ranks active, no shadow ranks).
- `scripts/run_standard_suite.sh` — GHZ-20, BV-16, QAOA-12, and VQE-10 at n=2, 4, 6, 8, and 10
  (one, three, five, seven, and nine workers), ten repeats.
- `docs/MULTIHOST.md` — two-/three-/four-VM TCP deployment runbook.
- `results/standard_scaling/` — logs, analysis, and summary.
- `results/standard_suite/` — logs, analysis, and summary.
- `results/multihost_deployment/` — 2/3/4-host logs, rank maps, summaries.
- `results/functional/` — ctest, backend-switch, embedding/attach logs.
- `evaluation/figures/fig_communication.py`,
  `evaluation/figures/fig_standard_scaling.py`, and
  `evaluation/figures/fig_apps_composition.py` — quantitative figure generation.
- `evaluation/figures/plot_style.py` — shared Nature-style typography and
  accessible palette.
- `evaluation/figures/source_data/` — communication and functional source data.
- `evaluation/figures/source/Figure+2.pptx` — editable source for Figure 2.

## Scope

The controlled performance study is one 12-vCPU host with OpenMPI shared
memory.  The deployment check uses two to four commodity cloud VMs over TCP.
The artifact does not claim physical-QPU performance, HPC-fabric scaling, or an
external integration case.  A vendor QPU adapter is a future ABI target; the
bundled device plugin is a test adapter.

## Citation

See `CITATION.cff`.  The SPE manuscript using this artifact is in the sibling
submission folder.

## License

GPL-3.0-only.
