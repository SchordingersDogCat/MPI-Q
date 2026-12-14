import re, statistics, pathlib, csv
root=pathlib.Path('.')
def parse_sampling(path):
    txt=path.read_text(errors='ignore')
    m=re.search(r'suite controller phase eval=0 first_task=1 n_tasks=(\d+) total_ms=([0-9.]+) build_ms=([0-9.]+) post_ms=([0-9.]+) wait_ms=([0-9.]+) parse_ms=([0-9.]+)',txt)
    if not m: return None
    total=float(m.group(2)); build=float(m.group(3)); post=float(m.group(4)); parse=float(m.group(6))
    workers=[float(x) for x in re.findall(r'suite worker phase task=\d+ compute_ms=([0-9.]+)',txt)]
    if not workers: return None
    wmax=max(workers)
    ctrl=build+post+parse
    comm=max(0.0,total-wmax-ctrl)
    return {'controller':ctrl,'communication':comm,'worker':wmax,'total':total}
def parse_vqe(path):
    txt=path.read_text(errors='ignore')
    m=re.search(r'suite vqe phase workers=(\d+) evaluations=(\d+) controller_ms=([0-9.]+) comm_out_ms=(-?[0-9.]+) comm_in_ms=(-?[0-9.]+) worker_ms=([0-9.]+) total_ms=([0-9.]+)',txt)
    if not m: return None
    return {'controller':float(m.group(3)),
            'communication':float(m.group(4))+float(m.group(5)),
            'worker':float(m.group(6)),
            'total':float(m.group(7))}
rows=[]
for app in ('ghz','bv','qaoa','vqe'):
    for w in (1,3,5,7,9):
        rep=[]
        for r in range(1,11):
            f=root/f'{app}_w{w}_r{r}.txt'
            if not f.exists(): continue
            d=parse_vqe(f) if app=='vqe' else parse_sampling(f)
            if d: rep.append(d)
        if not rep: continue
        d={k:statistics.median(x[k] for x in rep) for k in ('controller','communication','worker','total')}
        d['total_min']=min(x['total'] for x in rep)
        d['total_max']=max(x['total'] for x in rep)
        s=sum(d[k] for k in ('controller','communication','worker'))
        # normalize to the measured total (residual may differ slightly)
        scale=d['total']/s if s>0 else 1.0
        d={k:(d[k]*scale if k not in ('total','total_min','total_max') else d[k]) for k in d}
        rows.append({'app':app,'workers':w,**d})
with open('fig_apps_composition.csv','w',newline='') as fh:
    wr=csv.DictWriter(fh,fieldnames=['app','workers','controller','communication','worker','total','total_min','total_max'])
    wr.writeheader(); wr.writerows(rows)
for r in rows:
    c=r['controller']/r['total']*100; m=r['communication']/r['total']*100; w=r['worker']/r['total']*100
    print(f"{r['app']:5s} w={r['workers']} total={r['total']:.3f} ms  worker={w:.2f}%  comm={m:.2f}%  ctrl={c:.2f}%")
