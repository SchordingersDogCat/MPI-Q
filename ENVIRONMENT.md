# Tested environment and dependency matrix

This is the authoritative version matrix for reproducing the SPE evaluation.
Python packages are installed from `requirements.txt`; MPI, the C toolchain,
CMake, and Ninja are system dependencies and cannot be installed by `pip`.
The matching Ubuntu package list is in `requirements-system.txt`.

MPI is provided by the operating system and linked through `mpicc`; its
version must match across all hosts in a multi-host run.  The SPE evaluation
used OpenMPI 4.1.2.

## Tested versions

| Component | Tested version | Scope |
|---|---|---|
| Linux kernel | 6.8.0 | Controlled single host |
| Ubuntu | 22.04 | Two-/three-/four-VM deployment |
| GCC / build-essential | 11.4.0 | C11 runtime, tests, examples |
| CMake | 3.22.1 (minimum 3.16) | Build system |
| Ninja | 1.10.1 | Build generator |
| OpenMPI | 4.1.2 | MPI transport and runtime |
| Python | 3.10.12 | Evaluation and figure scripts |
| NumPy | 2.2.6 | Analysis and figures |
| Matplotlib | 3.10.9 | Figures |
| Qiskit | 1.4.6 | Optional Aer adapter |
| Qiskit Aer | 0.17.2 | Optional Aer adapter |
| cJSON | vendored source | JSON configuration; no system package |
| pthreads, libm, libdl | system glibc | Runtime libraries |

The controlled host was a 12-vCPU Intel Core i7-8700K with 7.7 GiB memory.
Each multi-host VM had 8 vCPUs and 15 GiB memory.

## Install

On Ubuntu 22.04, install the system toolchain:

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build \
  openmpi-bin libopenmpi-dev python3 python3-venv openssh-client
```

For the multi-host deployment check, install `openssh-server` on every VM and
configure passwordless SSH from the controller as described in
`docs/MULTIHOST.md`.

Install the Python packages:

```sh
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install --upgrade pip
python3 -m pip install -r requirements.txt
```

## Verify

```sh
gcc --version
cmake --version
ninja --version
mpirun --version
python3 --version
python3 -c 'import numpy, matplotlib, qiskit, qiskit_aer; print("Python packages OK")'
```

Ubuntu package versions change when the distribution repositories are
updated.  The table records the versions used for the reported experiments.
For a bit-exact environment, use an Ubuntu 22.04 snapshot/container and pin
the corresponding `apt` package versions; the Python versions are pinned in
`requirements.txt`.
