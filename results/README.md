# Evaluation results

- `standard_scaling/` — weak/strong scaling logs (world 2..12), `analyze.py`,
  and `SUMMARY.md`.
- `standard_suite/` — four-application logs at n=2, 4, 6, 8, and 10, `analyze.py`, the
  `fig_apps_composition.csv` source data, and `SUMMARY.md`.
- `functional/` — ctest, backend-switch, mock-device, embedding, and attach logs.
- `multihost_deployment/` — 2/3/4-VM TCP logs, hostfiles, rank maps, system and
  network measurements, `SUMMARY_ALL.md`, and `analyze_all.py`.
- `raw_mpi_baseline/` — local raw-MPI GHZ-8 application-control logs with `SUMMARY.md`.
- `vqe_phase/` — local state-preparation/Pauli-term microbenchmark and `SUMMARY.md`.

These results support the SPE manuscript; the earlier JSS-oriented
occupancy/code-size data is not part of version 3.2.0.
