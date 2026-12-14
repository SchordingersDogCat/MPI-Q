# Multi-host deployment check (MPI-Q)

This note records the two/three/four-VM deployment check used in the SPE
manuscript.  The VMs are not required to reproduce the numbers; the raw logs
are in `results/multihost_deployment/`.

## Topology and software

- 2, 3, or 4 Ubuntu 22.04 cloud VMs in one private subnet.
- 8 vCPU / 15 GiB per VM; OpenMPI 4.1.2; one rank per vCPU.
- 12 MPI ranks total.  Hostfiles: `hostfile.2` (6+6), `hostfile.3` (4+4+4),
  `hostfile.4` (3+3+3+3).
- Rank 0 is the classical controller; ranks 1..11 are quantum workers.
  `--map-by node` round-robins ranks across hosts.
- Cross-host peers use OpenMPI's `tcp` BTL; same-host peers may use `vader`.
  A strict TCP-only diagnostic uses `--mca btl tcp,self`.

## Prerequisites

- Passwordless SSH from the controller to all nodes and from the controller
  to itself (for `mpirun`).
- `/etc/hosts` entries `node1..node4` with private IPs.
- The same repository path on all nodes (`~/MPI-Q`) and the same
  OpenMPI version.  Build `build-cmake` on every node.
- Security group allowing TCP/UDP among the test nodes.

## Key MCA arguments

```sh
MCA="--mca pml ob1 --mca btl self,vader,tcp \
     --mca btl_tcp_if_exclude lo,docker0 \
     --mca oob_tcp_if_exclude lo,docker0"
```

For the strict TCP diagnostic:

```sh
--mca pml ob1 --mca btl tcp,self \
--mca btl_tcp_if_exclude lo,docker0 --mca oob_tcp_if_exclude lo,docker0 \
--mca btl_base_verbose 10
```

## Example runs

```sh
cd ~/MPI-Q
# rank map
mpirun --hostfile hostfile.4 -np 12 --map-by node --bind-to core \
  --display-map --report-bindings $MCA hostname

# 2-rank cross-host latency
MPIQ_CONFIG=$PWD/configs/world2_sim.json \
mpirun --hostfile hostfile.2 -np 2 --map-by node --bind-to core $MCA \
  -x MPIQ_CONFIG ./build-cmake/bench_latency

# 12-rank collectives
MPIQ_CONFIG=$PWD/configs/world12_hybrid.json \
mpirun --hostfile hostfile.4 -np 12 --map-by node --bind-to core $MCA \
  -x MPIQ_CONFIG ./build-cmake/bench_collectives

# embedding and attach across hosts
mpirun --hostfile hostfile.4 -np 4 --map-by node --bind-to core $MCA \
  --wdir $PWD ./build-cmake/test_embedding
mpirun --hostfile hostfile.4 -np 2 --map-by node --bind-to core $MCA \
  --wdir $PWD ./build-cmake/test_attach

# 12 ranks, 11 active workers, 1M GHZ-8 terminal samples/worker, 3 rounds
MPIQ_CONFIG=$PWD/configs/world12_hybrid.json MPIQ_ACTIVE_WORKERS=11 \
MPIQ_SAMPLING_SHOTS=1000000 MPIQ_SAMPLING_ROUNDS=3 \
mpirun --hostfile hostfile.4 -np 12 --map-by node --bind-to core $MCA \
  -x MPIQ_CONFIG -x MPIQ_ACTIVE_WORKERS -x MPIQ_SAMPLING_SHOTS \
  -x MPIQ_SAMPLING_ROUNDS ./build-cmake/sampling
```

The current four-application suite uses `suite_sampling` (GHZ-20, BV-16,
QAOA-12) and `suite_vqe` with the same `MPIQ_CONFIG`, `MPIQ_ACTIVE_WORKERS=11`,
and `--map-by node` mapping.  The archived multi-host check exercised GHZ,
QAOA, and VQE; BV was validated on the single host.

## Results and caveats

See `results/multihost_deployment/SUMMARY_ALL.md` for the 2/3/4-VM tables.

- This is a deployment/portability check, not a host-count scaling study:
  the total rank count is fixed at 12, so per-host ranks are 6/4/3.
- Cloud placement is not exposed; all VMs share one subnet.  Absolute times
  vary with network/CPU noise; use medians and repeats.
- No real QPU, no InfiniBand/UCX, no congestion/failure injection.
- The 4-host direct-MPI 27-28 ms steady-state observation was a transient
  cloud/CPU effect; an interleaved rerun shows parity with MPI-Q.
- Archived hostnames and private addresses are normalized to `node1..node4`
  and `10.0.0.1..4`; timing and correctness values are unchanged.
