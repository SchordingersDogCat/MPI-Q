# Changelog

## [3.2.0] - 2026-12-12

### Added

- Standard weak/strong scaling configurations and scripts on one 12-vCPU host.
- Standard four-application suite at n=2, 4, 6, 8, and 10 (1, 3, 5, 7, and 9 workers), ten repeats.
- Local VQE state-preparation/Pauli-term microbenchmark and raw-MPI GHZ-8 application control.
- Two-/three-/four-VM TCP deployment runbook, logs, rank maps, and summary.
- SPE-oriented artifact documentation and standard-scaling figure generation.
- Complete Python dependency file: `requirements.txt` pins NumPy, Matplotlib,
  Qiskit, and Qiskit Aer for evaluation, figures, and the optional adapter,
  with installation commands in the README and reproduction guide.
- `ENVIRONMENT.md` and `requirements-system.txt` document the tested GCC,
  CMake, Ninja, OpenMPI, Python, and system package versions; MPI remains a
  system dependency because pip cannot provide it.

### Changed

- Focused the artifact documentation on the SPE evaluation: controlled
  single-host study plus multi-host deployment check.
- Updated the communication figure layout to remove subfigure overlap.

### Removed

- Code-size/minimal experiment and occupancy-controlled evaluation scripts from
  the SPE artifact (the 3.1.5 history retains them).

## [3.1.5] - 2026-11-28

- GitHub-facing project layout, Qiskit Aer documentation, and full single-host
  JSS-oriented evaluation assets.

## Earlier versions

- 3.1.0--3.1.4: progressive single-host MPI-Q evaluation and artifact updates.
