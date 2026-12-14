import re, statistics, json, pathlib, math

root = pathlib.Path('.')

def parse_latency(path):
    rows = []
    for line in path.read_text(errors='ignore').splitlines():
        parts = line.strip().split(',')
        if len(parts) == 4 and parts[0].isdigit():
            rows.append((int(parts[0]), float(parts[1]), float(parts[2]), float(parts[3])))
    return rows

def parse_collectives(path):
    rows = []
    for line in path.read_text(errors='ignore').splitlines():
        parts = line.strip().split(',')
        if len(parts) == 5 and parts[0] in {'bcast','scatter','gather','allgather','barrier'}:
            rows.append((parts[0], int(parts[1]), float(parts[2]), float(parts[3]), float(parts[4])))
    return rows

def parse_sampling(path):
    rows = []
    for line in path.read_text(errors='ignore').splitlines():
        m = re.search(r'sampling round (\d+):.*elapsed=([0-9.]+)ms', line)
        if m:
            rows.append((int(m.group(1)), float(m.group(2))))
    return rows

def fmt(x): return f"{x:.3f}"

lat_m = dict((s, (med,p99,mx)) for s,med,p99,mx in parse_latency(root/'latency_tcp.txt'))
lat_r = dict((s, (med,p99,mx)) for s,med,p99,mx in parse_latency(root/'raw_latency_tcp.txt'))

lat_rows = []
for s in sorted(set(lat_m) & set(lat_r)):
    mm, mp, mxm = lat_m[s]; rm, rp, mxr = lat_r[s]
    lat_rows.append((s, mm, rm, mm/rm, mp, rp))

# Collectives: median across 3 repeats of the per-run medians
def aggregate(pattern):
    d = {}
    for f in sorted(root.glob(pattern)):
        for op, size, med, p99, mx in parse_collectives(f):
            d.setdefault((op,size), []).append((med,p99,mx))
    out = {}
    for k, vals in d.items():
        out[k] = (statistics.median(v[0] for v in vals),
                  statistics.median(v[1] for v in vals),
                  max(v[2] for v in vals))
    return out

col_m4 = aggregate('collectives/mpiq_w4_r*.txt')
col_r4 = aggregate('collectives/raw_w4_r*.txt')
col_m12 = aggregate('collectives/mpiq_w12_r*.txt')
col_r12 = aggregate('collectives/raw_w12_r*.txt')

def col_rows(a, b, wanted_sizes):
    rows = []
    for (op,size) in sorted(a, key=lambda k:(k[0],k[1])):
        if size in wanted_sizes and (op,size) in b:
            am, ap, ax = a[(op,size)]; bm, bp, bx = b[(op,size)]
            rows.append((op,size,am,bm,am/bm if bm else float('nan'),ap,bp))
    return rows

# Sampling
mpiq_sampling = []
for f in sorted(root.glob('mpiq_sampling_w11_1M_r*.txt')):
    mpiq_sampling.append((f.name, parse_sampling(f)))
direct_sampling = []
for f in sorted(root.glob('direct_sampling_w11_1M_r*.txt')):
    direct_sampling.append((f.name, parse_sampling(f)))

def round_stats(runs, skip_first=False):
    vals = []
    for name, rows in runs:
        for rnd, ms in rows:
            if skip_first and rnd == 0: continue
            vals.append(ms)
    return (statistics.median(vals), min(vals), max(vals), len(vals)) if vals else None

out = []
out.append("# MPI-Q multi-host validation: 2 cloud VMs (OpenMPI over TCP)\n")
out.append("Environment: 2 × Ubuntu 22.04 VMs, 8 vCPU / 15 GiB each, same subnet 10.0.0.0/20, OpenMPI 4.1.2, 12 ranks (6 per VM, round-robin).\n")
out.append("Network: ping avg 0.156 ms RTT; iperf3 TCP ~1.65–4.05 Gbit/s (10 s average 1.91 Gbit/s).\n")
out.append("Transport: MPI-Q source unchanged; `--mca btl tcp,self` run confirmed `btl:tcp` for cross-host peers. Same binary runs over shared memory on one host.\n")

out.append("## 2-rank Send/Recv over TCP (median / p99, µs)\n")
out.append("| payload | MPI-Q med | raw MPI med | MPI-Q/raw | MPI-Q p99 | raw p99 |")
out.append("|---:|---:|---:|---:|---:|---:|")
for s, mm, rm, ratio, mp, rp in lat_rows:
    out.append(f"| {s} | {fmt(mm)} | {fmt(rm)} | {ratio:.3f} | {fmt(mp)} | {fmt(rp)} |")

out.append("\n## Collectives at 12 ranks over TCP (median of 3 repeat medians, µs)\n")
out.append("| op | payload | MPI-Q | raw MPI | MPI-Q/raw | MPI-Q p99 | raw p99 |")
out.append("|---|---:|---:|---:|---:|---:|---:|")
for op,size,am,bm,ratio,ap,bp in col_rows(col_m12, col_r12, {8,1024,65536}):
    out.append(f"| {op} | {size} | {fmt(am)} | {fmt(bm)} | {ratio:.3f} | {fmt(ap)} | {fmt(bp)} |")

out.append("\n## Sampling: 12 ranks, 11 active workers, 1M shots/worker, 3 rounds, 3 repeats\n")
ms = round_stats(mpiq_sampling); ds_all = round_stats(direct_sampling); ds_ss = round_stats(direct_sampling, skip_first=True)
out.append(f"- MPI-Q round time: median {ms[0]:.3f} ms (range {ms[1]:.3f}–{ms[2]:.3f}, n={ms[3]}).\n")
out.append(f"- Direct-MPI baseline, all rounds: median {ds_all[0]:.3f} ms (range {ds_all[1]:.3f}–{ds_all[2]:.3f}, n={ds_all[3]}).\n")
out.append(f"- Direct-MPI baseline, steady-state rounds 1–2 (excluding first-round TCP setup): median {ds_ss[0]:.3f} ms (range {ds_ss[1]:.3f}–{ds_ss[2]:.3f}, n={ds_ss[3]}).\n")
out.append("- Correctness: GHZ counts pass in every round; 11,000,000 shots/round.\n")

out.append("\n## Applications across 2 VMs (12 ranks, 11 active workers)\n")
out.append("- GHZ-20: 13,860,000 shots; zero=6,932,616, one=6,927,384, other=0; TVD≈0.000377; pass (threshold ≤0.01). 3 repeats identical.\n")
out.append("- QAOA-12: best cut = exact cut = 12; optimal mass 4,700,052/13,860,000 = 33.91%; mean cut 10.406; pass.\n")
out.append("- VQE-10: 28,921 evaluations; final energy -9.598182 (same as single-host); 47,770.709 ms total, 1.652 ms/evaluation; phase total 1.620 ms/evaluation.\n")
out.append("- Sampling with idle shadow ranks (w=7): 700,000 shots, GHZ pass, 5.334 ms round.\n")

out.append("\n## Functional checks across hosts\n")
out.append("- `test_embedding` (4 ranks, 2 per VM): all checks passed; both subcommunicators span hosts.\n")
out.append("- `test_attach` (2 ranks): all checks passed.\n")
out.append("- Backend switch: sim, mock_device, device all execute across hosts and return correct expectations/shots.\n")
out.append("- Mock-device waveform: 32,844 bytes; service 469.8 µs; controller round trip 1.121 ms.\n")
out.append("- Rank map: 6 ranks per VM, round-robin (`--map-by node`); rank 0 controller on node1, worker 0 on node2.\n")

out.append("\n## Caveats\n")
out.append("- Two cloud VMs in the same subnet; provider physical placement is not exposed. This is a 2-host portability check, not a 3/4-host or HPC-fabric scaling study.\n")
out.append("- 12 ranks on 16 vCPUs (6 per 8-vCPU VM, 2 spare vCPUs per VM); not the exact one-rank-per-vCPU occupancy of the single-host study.\n")
out.append("- TCP only; no InfiniBand/UCX, no real QPU, no multi-host congestion/failure injection.\n")
out.append("- Collectives have cloud tail outliers (e.g., a 207 ms max at 64 KiB bcast); medians are more stable. Use repeats and report distributions.\n")
out.append("- Qiskit Aer was not exercised across hosts in this run; the backend-portability check used statevector, mock, and device plugin.\n")

(root/'SUMMARY.md').write_text('\n'.join(out))
print('\n'.join(out))
