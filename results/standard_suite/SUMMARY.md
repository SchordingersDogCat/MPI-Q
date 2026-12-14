# Standard four-application suite (single 12-vCPU host, shared memory)

World sizes n=2, 4, 6, 8, and 10 (1, 3, 5, 7, and 9 workers); all quantum ranks active; total 13,860,000 terminal samples per sampling app; VQE fixed 28,921 evaluations; 10 repeats.

## GHZ-20/BV-16/QAOA-12/VQE-10 correctness and total time

| app | workers | total time (ms) | worker compute mean/max (ms) | correctness |
|---|---:|---:|---|---|
| ghz | 1 | 648.8 | 655.3/705.5 | TVD=0.000284; other=0 |
| bv | 1 | 497.6 | 497.6/510.3 | 13860000/13860000 (100.00%) |
| qaoa | 1 | 677.9 | 675.9/695.8 | cut=12/12; optimal=33.95%; mean=10.407 |
| vqe | 1 | 15567.4 | 0.505 ms/eval | energy=-9.598182; 28921 evals |
| ghz | 3 | 317.9 | 306.6/330.1 | TVD=0.000336; other=0 |
| bv | 3 | 220.3 | 213.6/233.9 | 13860000/13860000 (100.00%) |
| qaoa | 3 | 277.6 | 268.0/285.9 | cut=12/12; optimal=33.94%; mean=10.407 |
| vqe | 3 | 21859.7 | 0.643 ms/eval | energy=-9.598182; 28921 evals |
| ghz | 5 | 274.9 | 270.6/311.5 | TVD=0.000117; other=0 |
| bv | 5 | 165.8 | 155.6/182.0 | 13860000/13860000 (100.00%) |
| qaoa | 5 | 199.0 | 187.7/214.0 | cut=12/12; optimal=33.93%; mean=10.406 |
| vqe | 5 | 29955.6 | 0.828 ms/eval | energy=-9.598182; 28921 evals |
| ghz | 7 | 279.3 | 268.5/290.0 | TVD=0.000097; other=0 |
| bv | 7 | 138.6 | 131.5/180.4 | 13860000/13860000 (100.00%) |
| qaoa | 7 | 149.3 | 140.2/150.9 | cut=12/12; optimal=33.91%; mean=10.406 |
| vqe | 7 | 35318.6 | 0.870 ms/eval | energy=-9.598182; 28921 evals |
| ghz | 9 | 312.4 | 302.5/330.3 | TVD=0.000344; other=0 |
| bv | 9 | 148.4 | 142.0/161.0 | 13860000/13860000 (100.00%) |
| qaoa | 9 | 142.3 | 133.4/174.0 | cut=12/12; optimal=33.91%; mean=10.406 |
| vqe | 9 | 43616.4 | 1.016 ms/eval | energy=-9.598182; 28921 evals |

## VQE phase decomposition (ms/evaluation)

| workers | controller | comm_out | comm_in | worker | total |
|---:|---:|---:|---:|---:|---:|
| 1 | 0.021 | 0.007 | 0.003 | 0.507 | 0.537 |
| 3 | 0.081 | 0.003 | 0.003 | 0.646 | 0.737 |
| 5 | 0.165 | 0.005 | 0.004 | 0.834 | 1.007 |
| 7 | 0.275 | 0.012 | 0.006 | 0.888 | 1.182 |
| 9 | 0.339 | 0.078 | 0.016 | 1.029 | 1.464 |