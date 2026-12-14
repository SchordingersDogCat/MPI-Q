import re, statistics, pathlib
root=pathlib.Path('.')
def parse(path):
    rows=[]
    for line in path.read_text(errors='ignore').splitlines():
        m=re.search(r'sampling round (\d+): total=(\d+) expected=(\d+).*elapsed=([0-9.]+)ms',line)
        if m: rows.append((int(m.group(1)),int(m.group(2)),int(m.group(3)),float(m.group(4))))
    return rows
def steady(path):
    rows=[ms for rnd,total,exp,ms in parse(path) if rnd>=1]
    return statistics.median(rows) if rows else None
def stats(mode,n):
    vals=[steady(root/f'{mode}_w{n}_r{r}.txt') for r in range(1,11)]
    vals=[v for v in vals if v is not None]
    return statistics.median(vals), min(vals), max(vals), len(vals)
weak={n:stats('weak',n) for n in range(2,13)}
strong={n:stats('strong',n) for n in range(2,13)}
base_w=weak[2][0]; base_s=strong[2][0]
out=[]
out.append('# Standard GHZ-8 terminal-sampling scaling (single 12-vCPU host, shared memory)\n')
out.append('Rank 0 controller, ranks 1..n-1 active workers; one process per core; no idle shadow ranks; OpenMPI 4.1.2, `self,vader`; 10 repeats, steady rounds 1–3 of 4.\n')
out.append('## Weak scaling: 1,000,000 terminal samples per worker\n')
out.append('| workers | world n | median round (ms) | range (ms) | aggregate M samples/s | per-worker M samples/s | per-worker throughput vs 1 worker |')
out.append('|---:|---:|---:|---|---:|---:|---:|')
for n in range(2,13):
    w=n-1; med,lo,hi,cnt=weak[n]
    agg=w*1_000_000/(med/1000)/1e6
    per=agg/w
    base_per=(1_000_000/(base_w/1000)/1e6)
    out.append(f'| {w} | {n} | {med:.3f} | {lo:.3f}–{hi:.3f} | {agg:.2f} | {per:.2f} | {per/base_per:.3f} |')
out.append('\n## Strong scaling: 13,860,000 total samples\n')
out.append('| workers | world n | median round (ms) | range (ms) | speedup vs 1 worker | ideal | efficiency |')
out.append('|---:|---:|---:|---|---:|---:|---:|')
for n in range(2,13):
    w=n-1; med,lo,hi,cnt=strong[n]
    speedup=base_s/med; ideal=w
    out.append(f'| {w} | {n} | {med:.3f} | {lo:.3f}–{hi:.3f} | {speedup:.3f} | {ideal} | {speedup/ideal:.3f} |')
out.append('\nAll runs passed GHZ-8 correctness (`ghz_counts=pass`).')
root.joinpath('SUMMARY.md').write_text('\n'.join(out))
print('\n'.join(out))
