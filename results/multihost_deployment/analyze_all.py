import re, statistics, pathlib

root = pathlib.Path('.')
def parse_collectives(path):
    rows=[]
    for line in path.read_text(errors='ignore').splitlines():
        p=line.strip().split(',')
        if len(p)==5 and p[0] in {'bcast','scatter','gather','allgather','barrier'}:
            rows.append((p[0],int(p[1]),float(p[2]),float(p[3]),float(p[4])))
    return rows
def parse_sampling(path):
    rows=[]
    for line in path.read_text(errors='ignore').splitlines():
        m=re.search(r'sampling round (\d+):.*elapsed=([0-9.]+)ms',line)
        if m: rows.append((int(m.group(1)),float(m.group(2))))
    return rows

def collectives(hosts):
    d={}
    for r in range(1,4):
        if hosts==2:
            files=[root/f'collectives/mpiq_w12_r{r}.txt', root/f'collectives/raw_w12_r{r}.txt']
        else:
            files=[root/f'{hosts}host/mpiq_collectives_w12_r{r}.txt', root/f'{hosts}host/raw_collectives_w12_r{r}.txt']
        for kind, f in zip(['mpiq','raw'], files):
            for op,size,med,p99,mx in parse_collectives(f):
                d.setdefault((kind,op,size),[]).append((med,p99,mx))
    return {k:(statistics.median(v[0] for v in vals),
               statistics.median(v[1] for v in vals),
               max(v[2] for v in vals)) for k,vals in d.items()}

def sampling(hosts):
    if hosts==2:
        md=sorted(root.glob('mpiq_sampling_w11_1M_r*.txt'))
        dd=sorted(root.glob('direct_sampling_w11_1M_r*.txt'))
    elif hosts==3:
        md=sorted(root.glob('3host/mpiq_sampling_w11_1M_r*.txt'))
        dd=sorted(root.glob('3host/direct_sampling_w11_1M_r*.txt'))
    else:
        md=sorted(root.glob('4host/interleaved_mpiq_*.txt'))
        dd=sorted(root.glob('4host/interleaved_direct_*.txt'))
    mvals=[]; dfirst=[]; dsteady=[]
    for f in md:
        for rnd,ms in parse_sampling(f):
            if rnd >= 1:
                mvals.append(ms)
    for f in dd:
        for rnd,ms in parse_sampling(f):
            if rnd==0: dfirst.append(ms)
            else: dsteady.append(ms)
    return (statistics.median(mvals), min(mvals), max(mvals), len(mvals),
            statistics.median(dfirst), min(dfirst), max(dfirst), len(dfirst),
            statistics.median(dsteady), min(dsteady), max(dsteady), len(dsteady))

def find(hosts, name):
    p = root/name if hosts==2 else root/f'{hosts}host'/name
    return p if p.exists() else None
def lines(hosts, name):
    p=find(hosts,name); return p.read_text(errors='ignore').splitlines() if p else []
def app_summary(hosts):
    out={}
    for l in lines(hosts,'suite_ghz20_w11_r1.txt'):
        if 'suite correctness' in l: out['ghz']=l.strip()
    for app,name in [('qaoa','suite_qaoa_w11.txt')]:
        for l in lines(hosts,name):
            if 'suite correctness' in l: out[app]=l.strip()
    for l in lines(hosts,'suite_vqe_w11.txt'):
        if 'VQE:' in l and 'evaluations' in l: out['vqe_time']=l.strip()
        if 'suite vqe correctness' in l: out['vqe']=l.strip()
    return out

s=[]
s.append('# MPI-Q multi-host validation: 2/3/4 cloud VMs over TCP\n')
s.append('Environment: Ubuntu 22.04, 8 vCPU / 15 GiB per VM, same subnet 10.0.0.0/20, OpenMPI 4.1.2, 12 ranks total; per-host ranks 6/4/3 for 2/3/4 VMs; `--map-by node` round-robin.\n')
s.append('Transport: MPI-Q source unchanged; cross-host peers used `btl:tcp` (verified with `--mca btl tcp,self --mca btl_base_verbose 10`). The 4-host sampling row uses the interleaved 3-pair check (MPI-Q/direct alternating) to remove cloud transients.\n')

s.append('\n## 12-rank collectives over TCP (median of 3 repeat medians, µs)\n')
s.append('| hosts | op | payload | MPI-Q | raw MPI | MPI-Q/raw | MPI-Q p99 | raw p99 |')
s.append('|---:|---|---:|---:|---:|---:|---:|---:|')
for hosts in (2,3,4):
    c=collectives(hosts)
    for op in ('bcast','scatter','gather','allgather'):
        for size in (8,1024,65536):
            a=c.get(('mpiq',op,size)); b=c.get(('raw',op,size))
            if not a or not b: continue
            s.append(f'| {hosts} | {op} | {size} | {a[0]:.3f} | {b[0]:.3f} | {a[0]/b[0]:.3f} | {a[1]:.3f} | {b[1]:.3f} |')

s.append('\n## Sampling: 12 ranks, 11 active workers, 1M GHZ-8 terminal samples/worker, steady rounds (ms)\n')
s.append('| hosts | MPI-Q median (range) | direct first round median | direct steady median (range) | MPI-Q/direct steady |')
s.append('|---:|---|---:|---|---:|---:|')
for hosts in (2,3,4):
    m=sampling(hosts)
    s.append(f'| {hosts} | {m[0]:.3f} ({m[1]:.3f}–{m[2]:.3f}, n={m[3]}) | {m[4]:.3f} | {m[8]:.3f} ({m[9]:.3f}–{m[10]:.3f}, n={m[11]}) | {m[0]/m[8]:.3f} |')

s.append('\n## 4-host interleaved check\n')
s.append('- Original 4-host run had direct-MPI steady rounds at 27–28 ms; an interleaved MPI-Q/direct 3-pair rerun gave MPI-Q 39.0–40.0 ms (median 39.46 ms) and direct steady 28.1–41.1 ms (all six values median 39.07 ms; pairs 2–3 median 39.54 ms). The 27–28 ms value was a transient cloud/CPU effect, not a stable 1.47× difference.')
s.append('- Direct baseline first round still shows 77–82 ms (TCP/setup) vs MPI-Q ~39–40 ms; steady-state parity is the relevant comparison.')

s.append('\n## Applications across 2/3/4 VMs (12 ranks, 11 active workers)\n')
for hosts in (2,3,4):
    a=app_summary(hosts)
    s.append(f'\n### {hosts} VMs\n')
    s.append(f'- GHZ-20: {a.get("ghz","MISSING")}')
    s.append(f'- QAOA-12: {a.get("qaoa","MISSING")}')
    s.append(f'- VQE-10: {a.get("vqe","MISSING")}')
    s.append(f'- VQE time: {a.get("vqe_time","MISSING")}')
    emb=find(hosts,'embedding.txt'); att=find(hosts,'test_attach.txt')
    s.append(f'- embedding: {emb.read_text(errors="ignore").strip().splitlines()[-1] if emb else "MISSING"}')
    s.append(f'- attach: {att.read_text(errors="ignore").strip().splitlines()[-1] if att else "MISSING"}')

s.append('\n## Network and rank maps\n')
s.append('- 2 VMs: ping node1→node2 avg 0.156 ms; iperf3 ~1.65–4.05 Gbit/s (10 s avg 1.91 Gbit/s).')
s.append('- 3/4 VMs: ping node1→node3 0.194 ms, node1→node4 0.203 ms; iperf3 node1→node3 3.30–3.33 Gbit/s (17,380 retries).')
s.append('- Rank maps: 3 VMs = 4/4/4; 4 VMs = 3/3/3/3 (`3host/map_counts.txt`, `4host/map_counts.txt`).')

s.append('\n## Caveats\n')
s.append('- Cloud placement is not exposed; all VMs are in one subnet. This is a portability/deployment check, not an HPC-fabric scaling study.')
s.append('- 12 ranks on 8 vCPU per VM; per-host ranks 6/4/3 for 2/3/4 VMs, so host-count comparisons are not pure rank-scaling comparisons.')
s.append('- TCP only; no InfiniBand/UCX, no real QPU, no congestion/failure injection.')
s.append('- Cloud tail outliers exist in collectives; use medians/repeats. 3-host collectives are slower than 2/4-host in this window, consistent with node3 network variability (iperf3 retries), not a monotonic host-count trend.')
s.append('- VQE wall times vary by host count (2: 47.77 s; 3: 37.36 s; 4: 41.26 s), consistent with cloud noise; final energy is identical (-9.598182).')

(root/'SUMMARY_ALL.md').write_text('\n'.join(s))
print('\n'.join(s))
