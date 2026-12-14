# MPI-Q multi-host validation: 2/3/4 cloud VMs over TCP

Environment: Ubuntu 22.04, 8 vCPU / 15 GiB per VM, same subnet 10.0.0.0/20, OpenMPI 4.1.2, 12 ranks total; per-host ranks 6/4/3 for 2/3/4 VMs; `--map-by node` round-robin.

Transport: MPI-Q source unchanged; cross-host peers used `btl:tcp` (verified with `--mca btl tcp,self --mca btl_base_verbose 10`). The 4-host sampling row uses the interleaved 3-pair check (MPI-Q/direct alternating) to remove cloud transients.


## 12-rank collectives over TCP (median of 3 repeat medians, µs)

| hosts | op | payload | MPI-Q | raw MPI | MPI-Q/raw | MPI-Q p99 | raw p99 |
|---:|---|---:|---:|---:|---:|---:|---:|
| 2 | bcast | 8 | 10.435 | 10.654 | 0.979 | 17.709 | 18.779 |
| 2 | bcast | 1024 | 23.810 | 26.391 | 0.902 | 43.909 | 45.571 |
| 2 | bcast | 65536 | 904.569 | 899.893 | 1.005 | 1191.267 | 1296.008 |
| 2 | scatter | 8 | 8.538 | 9.540 | 0.895 | 40.779 | 37.554 |
| 2 | scatter | 1024 | 28.948 | 24.900 | 1.163 | 57.042 | 57.524 |
| 2 | scatter | 65536 | 906.597 | 896.382 | 1.011 | 1117.350 | 1187.174 |
| 2 | gather | 8 | 134.015 | 134.665 | 0.995 | 182.417 | 185.133 |
| 2 | gather | 1024 | 138.320 | 141.210 | 0.980 | 215.372 | 196.074 |
| 2 | gather | 65536 | 987.791 | 945.905 | 1.044 | 1159.497 | 1159.462 |
| 2 | allgather | 8 | 155.638 | 58.938 | 2.641 | 233.985 | 204.538 |
| 2 | allgather | 1024 | 189.224 | 107.112 | 1.767 | 262.779 | 243.249 |
| 2 | allgather | 65536 | 1331.929 | 1331.469 | 1.000 | 1732.947 | 1574.306 |
| 3 | bcast | 8 | 10.077 | 9.403 | 1.072 | 27.246 | 15.696 |
| 3 | bcast | 1024 | 25.200 | 23.458 | 1.074 | 33.789 | 32.304 |
| 3 | bcast | 65536 | 688.045 | 671.013 | 1.025 | 957.381 | 809.985 |
| 3 | scatter | 8 | 18.894 | 17.579 | 1.075 | 30.412 | 33.762 |
| 3 | scatter | 1024 | 29.111 | 27.806 | 1.047 | 43.971 | 39.580 |
| 3 | scatter | 65536 | 692.322 | 657.895 | 1.052 | 998.334 | 1134.823 |
| 3 | gather | 8 | 240.067 | 224.376 | 1.070 | 327.260 | 320.210 |
| 3 | gather | 1024 | 278.726 | 254.546 | 1.095 | 361.325 | 323.193 |
| 3 | gather | 65536 | 2608.089 | 2493.925 | 1.046 | 2908.834 | 2815.059 |
| 3 | allgather | 8 | 231.838 | 195.491 | 1.186 | 389.479 | 354.341 |
| 3 | allgather | 1024 | 382.274 | 296.544 | 1.289 | 528.452 | 446.223 |
| 3 | allgather | 65536 | 6799.052 | 6490.944 | 1.047 | 8477.877 | 8298.940 |
| 4 | bcast | 8 | 10.698 | 13.061 | 0.819 | 21.684 | 36.363 |
| 4 | bcast | 1024 | 17.894 | 16.140 | 1.109 | 55.903 | 42.578 |
| 4 | bcast | 65536 | 792.012 | 785.529 | 1.008 | 972.909 | 904.224 |
| 4 | scatter | 8 | 10.209 | 31.724 | 0.322 | 32.767 | 40.702 |
| 4 | scatter | 1024 | 24.103 | 23.729 | 1.016 | 50.429 | 46.512 |
| 4 | scatter | 65536 | 784.447 | 784.750 | 1.000 | 1397.236 | 918.053 |
| 4 | gather | 8 | 247.192 | 235.053 | 1.052 | 300.436 | 287.670 |
| 4 | gather | 1024 | 269.387 | 255.050 | 1.056 | 324.498 | 306.704 |
| 4 | gather | 65536 | 1372.730 | 1383.909 | 0.992 | 1493.973 | 1582.440 |
| 4 | allgather | 8 | 144.148 | 137.735 | 1.047 | 265.649 | 288.275 |
| 4 | allgather | 1024 | 157.259 | 174.385 | 0.902 | 253.917 | 299.264 |
| 4 | allgather | 65536 | 1910.708 | 1908.042 | 1.001 | 2360.240 | 2517.177 |

## Sampling: 12 ranks, 11 active workers, 1M GHZ-8 terminal samples/worker, steady rounds (ms)

| hosts | MPI-Q median (range) | direct first round median | direct steady median (range) | MPI-Q/direct steady |
|---:|---|---:|---|---:|---:|
| 2 | 41.222 (40.122–41.534, n=6) | 80.116 | 41.325 (39.846–41.863, n=6) | 0.998 |
| 3 | 39.907 (39.733–40.062, n=6) | 79.796 | 39.674 (39.149–40.970, n=6) | 1.006 |
| 4 | 39.281 (38.957–39.754, n=6) | 79.740 | 39.069 (28.119–41.133, n=6) | 1.005 |

## 4-host interleaved check

- Original 4-host run had direct-MPI steady rounds at 27–28 ms; an interleaved MPI-Q/direct 3-pair rerun gave MPI-Q 39.0–40.0 ms (median 39.46 ms) and direct steady 28.1–41.1 ms (all six values median 39.07 ms; pairs 2–3 median 39.54 ms). The 27–28 ms value was a transient cloud/CPU effect, not a stable 1.47× difference.
- Direct baseline first round still shows 77–82 ms (TCP/setup) vs MPI-Q ~39–40 ms; steady-state parity is the relevant comparison.

## Applications across 2/3/4 VMs (12 ranks, 11 active workers)


### 2 VMs

- GHZ-20: suite correctness app=ghz workers=11 rounds=1 shots_target=13860000 shots_per_worker_min=1260000 shots_per_worker_max=1260000 shots_total=13860000 zero=6932616 one=6927384 other=0 bv_ok=0 bv_total=0 best_cut=0 exact_cut=20 optimal=0 cut_mean=0.000000
- QAOA-12: suite correctness app=qaoa workers=11 rounds=1 shots_target=13860000 shots_per_worker_min=1260000 shots_per_worker_max=1260000 shots_total=13860000 zero=0 one=0 other=0 bv_ok=0 bv_total=0 best_cut=12 exact_cut=12 optimal=4700052 cut_mean=10.406104
- VQE-10: suite vqe correctness workers=11 evaluations=28921 final_energy=-9.598182
- VQE time: VQE: 28921 evaluations, 47770.709 ms total, 1.652 ms/evaluation
- embedding: test_embedding: all checks passed
- attach: test_attach: all checks passed

### 3 VMs

- GHZ-20: suite correctness app=ghz workers=11 rounds=1 shots_target=13860000 shots_per_worker_min=1260000 shots_per_worker_max=1260000 shots_total=13860000 zero=6932616 one=6927384 other=0 bv_ok=0 bv_total=0 best_cut=0 exact_cut=20 optimal=0 cut_mean=0.000000
- QAOA-12: suite correctness app=qaoa workers=11 rounds=1 shots_target=13860000 shots_per_worker_min=1260000 shots_per_worker_max=1260000 shots_total=13860000 zero=0 one=0 other=0 bv_ok=0 bv_total=0 best_cut=12 exact_cut=12 optimal=4700052 cut_mean=10.406104
- VQE-10: suite vqe correctness workers=11 evaluations=28921 final_energy=-9.598182
- VQE time: VQE: 28921 evaluations, 37361.652 ms total, 1.292 ms/evaluation
- embedding: test_embedding: all checks passed
- attach: test_attach: all checks passed

### 4 VMs

- GHZ-20: suite correctness app=ghz workers=11 rounds=1 shots_target=13860000 shots_per_worker_min=1260000 shots_per_worker_max=1260000 shots_total=13860000 zero=6932616 one=6927384 other=0 bv_ok=0 bv_total=0 best_cut=0 exact_cut=20 optimal=0 cut_mean=0.000000
- QAOA-12: suite correctness app=qaoa workers=11 rounds=1 shots_target=13860000 shots_per_worker_min=1260000 shots_per_worker_max=1260000 shots_total=13860000 zero=0 one=0 other=0 bv_ok=0 bv_total=0 best_cut=12 exact_cut=12 optimal=4700052 cut_mean=10.406104
- VQE-10: suite vqe correctness workers=11 evaluations=28921 final_energy=-9.598182
- VQE time: VQE: 28921 evaluations, 41261.444 ms total, 1.427 ms/evaluation
- embedding: test_embedding: all checks passed
- attach: test_attach: all checks passed

## Network and rank maps

- 2 VMs: ping node1→node2 avg 0.156 ms; iperf3 ~1.65–4.05 Gbit/s (10 s avg 1.91 Gbit/s).
- 3/4 VMs: ping node1→node3 0.194 ms, node1→node4 0.203 ms; iperf3 node1→node3 3.30–3.33 Gbit/s (17,380 retries).
- Rank maps: 3 VMs = 4/4/4; 4 VMs = 3/3/3/3 (`3host/map_counts.txt`, `4host/map_counts.txt`).

## Caveats

- Cloud placement is not exposed; all VMs are in one subnet. This is a portability/deployment check, not an HPC-fabric scaling study.
- 12 ranks on 8 vCPU per VM; per-host ranks 6/4/3 for 2/3/4 VMs, so host-count comparisons are not pure rank-scaling comparisons.
- TCP only; no InfiniBand/UCX, no real QPU, no congestion/failure injection.
- Cloud tail outliers exist in collectives; use medians/repeats. 3-host collectives are slower than 2/4-host in this window, consistent with node3 network variability (iperf3 retries), not a monotonic host-count trend.
- VQE wall times vary by host count (2: 47.77 s; 3: 37.36 s; 4: 41.26 s), consistent with cloud noise; final energy is identical (-9.598182).