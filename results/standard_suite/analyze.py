import re, statistics, pathlib
root=pathlib.Path('.')
def parse(path):
    d={}
    txt=path.read_text(errors='ignore')
    m=re.search(r'suite correctness app=(\w+) workers=(\d+).*shots_total=(\d+) zero=(\d+) one=(\d+) other=(\d+) bv_ok=(\d+) bv_total=(\d+) best_cut=(\d+) exact_cut=(\d+) optimal=(\d+) cut_mean=([0-9.]+)',txt)
    if m:
        d['app']=m.group(1); d['workers']=int(m.group(2)); d['shots_total']=int(m.group(3));
        d['zero']=int(m.group(4)); d['one']=int(m.group(5)); d['other']=int(m.group(6));
        d['bv_ok']=int(m.group(7)); d['bv_total']=int(m.group(8));
        d['best_cut']=int(m.group(9)); d['exact_cut']=int(m.group(10)); d['optimal']=int(m.group(11)); d['cut_mean']=float(m.group(12))
    for line in txt.splitlines():
        m=re.search(r'suite controller phase eval=0 first_task=1 n_tasks=(\d+) total_ms=([0-9.]+) build_ms=([0-9.]+) post_ms=([0-9.]+) wait_ms=([0-9.]+) parse_ms=([0-9.]+)',line)
        if m:
            d['n_tasks']=int(m.group(1)); d['total_ms']=float(m.group(2)); d['build_ms']=float(m.group(3)); d['post_ms']=float(m.group(4)); d['wait_ms']=float(m.group(5)); d['parse_ms']=float(m.group(6))
        m=re.search(r'suite worker phase task=\d+ compute_ms=([0-9.]+)',line)
        if m:
            d.setdefault('worker_compute',[]).append(float(m.group(1)))
        m=re.search(r'VQE: 28921 evaluations, ([0-9.]+) ms total, ([0-9.]+) ms/evaluation',line)
        if m:
            d['vqe_total_ms']=float(m.group(1)); d['vqe_ms_eval']=float(m.group(2))
        m=re.search(r'suite vqe correctness workers=(\d+) evaluations=(\d+) final_energy=(-?[0-9.]+)',line)
        if m:
            d['vqe_workers']=int(m.group(1)); d['vqe_evals']=int(m.group(2)); d['vqe_energy']=float(m.group(3))
            d['app']='vqe'; d['workers']=d['vqe_workers']
        m=re.search(r'suite vqe phase workers=(\d+) evaluations=(\d+) controller_ms=([0-9.]+) comm_out_ms=(-?[0-9.]+) comm_in_ms=(-?[0-9.]+) worker_ms=([0-9.]+) total_ms=([0-9.]+)',line)
        if m:
            d['vqe_controller_ms']=float(m.group(3)); d['vqe_comm_out_ms']=float(m.group(4)); d['vqe_comm_in_ms']=float(m.group(5)); d['vqe_worker_ms']=float(m.group(6)); d['vqe_phase_total_ms']=float(m.group(7))
    return d
rows=[]
for f in sorted(root.glob('*.txt')):
    d=parse(f); d['file']=f.name; rows.append(d)
out=[]
out.append('# Standard four-application suite (single 12-vCPU host, shared memory)\n')
out.append('World sizes n=2, 4, 6, 8, and 10 (1, 3, 5, 7, and 9 workers); all quantum ranks active; total 13,860,000 terminal samples per sampling app; VQE fixed 28,921 evaluations; 10 repeats.\n')
out.append('## GHZ-20/BV-16/QAOA-12/VQE-10 correctness and total time\n')
out.append('| app | workers | total time (ms) | worker compute mean/max (ms) | correctness |')
out.append('|---|---:|---:|---|---|')
for w in (1,3,5,7,9):
    for app in ('ghz','bv','qaoa','vqe'):
        rs=[r for r in rows if r.get('app')==app and r.get('workers')==w]
        if not rs: continue
        if app=='ghz':
            r=rs[0]; total=r['zero']+r['one']+r['other']; tvd=abs(r['zero']/total-0.5)+abs(r['one']/total-0.5)
            corr=f"TVD={tvd:.6f}; other={r['other']}"
            tot=statistics.median([x.get('total_ms',float('nan')) for x in rs])
            wc=[v for x in rs for v in x.get('worker_compute',[])]
            wcs=f"{statistics.mean(wc):.1f}/{max(wc):.1f}" if wc else "-"
        elif app=='bv':
            r=rs[0]; corr=f"{r['bv_ok']}/{r['bv_total']} ({100*r['bv_ok']/max(1,r['bv_total']):.2f}%)"
            tot=statistics.median([x.get('total_ms',float('nan')) for x in rs]); wc=[v for x in rs for v in x.get('worker_compute',[])]; wcs=f"{statistics.mean(wc):.1f}/{max(wc):.1f}"
        elif app=='qaoa':
            r=rs[0]; corr=f"cut={r['best_cut']}/{r['exact_cut']}; optimal={100*r['optimal']/max(1,r['shots_total']):.2f}%; mean={r['cut_mean']:.3f}"
            tot=statistics.median([x.get('total_ms',float('nan')) for x in rs]); wc=[v for x in rs for v in x.get('worker_compute',[])]; wcs=f"{statistics.mean(wc):.1f}/{max(wc):.1f}"
        else:
            r=rs[0]; corr=f"energy={r['vqe_energy']:.6f}; {r['vqe_evals']} evals"
            tot=statistics.median([x.get('vqe_total_ms',float('nan')) for x in rs]); wcs=f"{r.get('vqe_worker_ms',float('nan')):.3f} ms/eval"
            tot=tot if not (isinstance(tot,float) and tot!=tot) else float('nan')
        out.append(f"| {app} | {w} | {tot:.1f} | {wcs} | {corr} |")
out.append('\n## VQE phase decomposition (ms/evaluation)\n')
out.append('| workers | controller | comm_out | comm_in | worker | total |')
out.append('|---:|---:|---:|---:|---:|---:|')
for w in (1,3,5,7,9):
    rs=[x for x in rows if x.get('app')=='vqe' and x.get('workers')==w]
    def med(key):
        return statistics.median(x[key] for x in rs)
    out.append(f"| {w} | {med('vqe_controller_ms'):.3f} | {med('vqe_comm_out_ms'):.3f} | {med('vqe_comm_in_ms'):.3f} | {med('vqe_worker_ms'):.3f} | {med('vqe_phase_total_ms'):.3f} |")
root.joinpath('SUMMARY.md').write_text('\n'.join(out))
print('\n'.join(out))
