# MPI-Q multi-host validation: 2 cloud VMs (OpenMPI over TCP)

Environment: 2 × Ubuntu 22.04 VMs, 8 vCPU / 15 GiB each, same subnet 10.0.0.0/20, OpenMPI 4.1.2, 12 ranks (6 per VM, round-robin).

Network: ping avg 0.156 ms RTT; iperf3 TCP ~1.65–4.05 Gbit/s (10 s average 1.91 Gbit/s).

Transport: MPI-Q source unchanged; `--mca btl tcp,self` run confirmed `btl:tcp` for cross-host peers. Same binary runs over shared memory on one host.

## 2-rank Send/Recv over TCP (median / p99, µs)

| payload | MPI-Q med | raw MPI med | MPI-Q/raw | MPI-Q p99 | raw p99 |
|---:|---:|---:|---:|---:|---:|
| 8 | 61.463 | 60.881 | 1.010 | 88.904 | 88.731 |
| 64 | 61.815 | 60.808 | 1.017 | 88.987 | 87.799 |
| 256 | 62.222 | 62.765 | 0.991 | 87.389 | 86.975 |
| 1024 | 62.086 | 61.735 | 1.006 | 81.368 | 84.557 |
| 4096 | 95.828 | 96.140 | 0.997 | 131.107 | 132.773 |
| 16384 | 165.766 | 165.148 | 1.004 | 203.564 | 206.009 |
| 65536 | 545.471 | 546.759 | 0.998 | 613.763 | 636.909 |
| 262144 | 1340.709 | 1372.842 | 0.977 | 1534.060 | 1655.046 |
| 1048576 | 4536.311 | 4565.792 | 0.994 | 4990.039 | 5056.064 |

## Collectives at 12 ranks over TCP (median of 3 repeat medians, µs)

| op | payload | MPI-Q | raw MPI | MPI-Q/raw | MPI-Q p99 | raw p99 |
|---|---:|---:|---:|---:|---:|---:|
| allgather | 8 | 155.638 | 58.938 | 2.641 | 233.985 | 204.538 |
| allgather | 1024 | 189.224 | 107.112 | 1.767 | 262.779 | 243.249 |
| allgather | 65536 | 1331.929 | 1331.469 | 1.000 | 1732.947 | 1574.306 |
| bcast | 8 | 10.435 | 10.654 | 0.979 | 17.709 | 18.779 |
| bcast | 1024 | 23.810 | 26.391 | 0.902 | 43.909 | 45.571 |
| bcast | 65536 | 904.569 | 899.893 | 1.005 | 1191.267 | 1296.008 |
| gather | 8 | 134.015 | 134.665 | 0.995 | 182.417 | 185.133 |
| gather | 1024 | 138.320 | 141.210 | 0.980 | 215.372 | 196.074 |
| gather | 65536 | 987.791 | 945.905 | 1.044 | 1159.497 | 1159.462 |
| scatter | 8 | 8.538 | 9.540 | 0.895 | 40.779 | 37.554 |
| scatter | 1024 | 28.948 | 24.900 | 1.163 | 57.042 | 57.524 |
| scatter | 65536 | 906.597 | 896.382 | 1.011 | 1117.350 | 1187.174 |

## Sampling: 12 ranks, 11 active workers, 1M shots/worker, 3 rounds, 3 repeats

- MPI-Q round time: median 41.283 ms (range 40.122–41.952, n=9).

- Direct-MPI baseline, all rounds: median 41.435 ms (range 39.846–89.250, n=9).

- Direct-MPI baseline, steady-state rounds 1–2 (excluding first-round TCP setup): median 41.325 ms (range 39.846–41.863, n=6).

- Correctness: GHZ counts pass in every round; 11,000,000 shots/round.


## Applications across 2 VMs (12 ranks, 11 active workers)

- GHZ-20: 13,860,000 shots; zero=6,932,616, one=6,927,384, other=0; TVD≈0.000377; pass (threshold ≤0.01). 3 repeats identical.


- QAOA-12: best cut = exact cut = 12; optimal mass 4,700,052/13,860,000 = 33.91%; mean cut 10.406; pass.

- VQE-10: 28,921 evaluations; final energy -9.598182 (same as single-host); 47,770.709 ms total, 1.652 ms/evaluation; phase total 1.620 ms/evaluation.

- Sampling with idle shadow ranks (w=7): 700,000 shots, GHZ pass, 5.334 ms round.


## Functional checks across hosts

- `test_embedding` (4 ranks, 2 per VM): all checks passed; both subcommunicators span hosts.

- `test_attach` (2 ranks): all checks passed.

- Backend switch: sim, mock_device, device all execute across hosts and return correct expectations/shots.

- Mock-device waveform: 32,844 bytes; service 469.8 µs; controller round trip 1.121 ms.

- Rank map: 6 ranks per VM, round-robin (`--map-by node`); rank 0 controller on node1, worker 0 on node2.


## Caveats

- Two cloud VMs in the same subnet; provider physical placement is not exposed. This is a 2-host portability check, not a 3/4-host or HPC-fabric scaling study.

- 12 ranks on 16 vCPUs (6 per 8-vCPU VM, 2 spare vCPUs per VM); not the exact one-rank-per-vCPU occupancy of the single-host study.

- TCP only; no InfiniBand/UCX, no real QPU, no multi-host congestion/failure injection.

- Collectives have cloud tail outliers (e.g., a 207 ms max at 64 KiB bcast); medians are more stable. Use repeats and report distributions.

- Qiskit Aer was not exercised across hosts in this run; the backend-portability check used statevector, mock, and device plugin.
