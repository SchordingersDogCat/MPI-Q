# Reproducing the SPE evaluation

## Environment

The controlled evaluation used Linux x86-64, OpenMPI 4.1.2, Python 3.10.12,
NumPy 2.2.6, and Matplotlib 3.10.9.  The complete tested matrix, including
GCC, CMake, Ninja, and Qiskit versions, is in `ENVIRONMENT.md`; the matching
Ubuntu package list is in `requirements-system.txt`.  On Ubuntu 22.04,
install the system toolchain with:

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build \
  openmpi-bin libopenmpi-dev python3 python3-venv
```

The evaluation, figure, and optional Qiskit scripts need Python >= 3.10.
Install every pinned Python dependency with:

```sh
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install --upgrade pip
python3 -m pip install -r requirements.txt
```

The C runtime, examples, benchmarks, and CTest suite do not need Python
packages.  The optional Qiskit Aer adapter can also be isolated with
`./scripts/setup_qiskit_aer.sh`; that script installs the same
`requirements.txt` into `.venv-qiskit2`.

## Build and test

```sh
./scripts/build_local.sh build-cmake
ctest --test-dir build-cmake --output-on-failure
```

The test suite contains eighteen tests and uses OpenMPI's shared-memory path.

## Standard weak/strong scaling (one 12-vCPU host)

```sh
./scripts/run_standard_scaling.sh
python3 results/standard_scaling/analyze.py
```

The script uses world sizes 2..12: rank 0 is the controller and all quantum
ranks are active.  Weak scaling gives each worker 1,000,000 GHZ-8 terminal samples; strong
scaling fixes the total at 13,860,000 terminal samples.  Each run has four rounds; rounds
1--3 are steady state; each configuration is repeated ten times.  Results are
written to `results/standard_scaling/`.

## Four-application suite (one 12-vCPU host)

```sh
./scripts/run_standard_suite.sh
python3 results/standard_suite/analyze.py
./scripts/run_raw_mpi_baseline.sh
```

The scaling workload is GHZ-8 terminal sampling.  The application suite runs GHZ-20, BV-16, QAOA-12, and VQE-10 at n=2, 4, 6, 8, and 10 (1, 3, 5, 7, and 9 workers) with ten
repeats; results are in `results/standard_suite/`.  A local raw-MPI
application control is in `results/raw_mpi_baseline/`.

## Communication microbenchmarks

The communication figure uses `evaluation/figures/source_data/` and
`evaluation/figures/fig_communication.py`.  The raw OpenMPI baseline can be
rebuilt with `scripts/run_mpi_baseline.sh`.

## Multi-host deployment check

See `docs/MULTIHOST.md`.  It requires two to four nodes in one subnet, password-
less SSH, the same repository path on every node, and the same OpenMPI version.
The archived logs are in `results/multihost_deployment/`.

## Optional Qiskit Aer adapter

`scripts/run_qiskit_aer_test.sh` and `scripts/run_qiskit_aer_experiments.sh`
exercise the simulator-class adapter when Qiskit Aer is installed.  The
adapter's tested Python environment is pinned in `requirements.txt`
(`qiskit==1.4.6`, `qiskit-aer==0.17.2`) and can be created with:

```sh
./scripts/setup_qiskit_aer.sh
```

The SPE multi-host check uses the statevector, mock, and device-plugin paths.

## Scope

Single-host controlled results use OpenMPI shared memory.  The deployment check
uses commodity cloud TCP.  No physical QPU, InfiniBand/UCX, congestion/failure
injection, or external integration case is claimed.
