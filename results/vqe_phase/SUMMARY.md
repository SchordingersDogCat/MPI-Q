# VQE phase microbenchmark

10-qubit, 12-layer ansatz; 200 iterations per measurement; five independent runs.
Times are medians across runs for the full circuit execution.

| terms | total (ms) | range (ms) |
|---:|---:|---|
| 0 (state preparation) | 0.339 | 0.329–0.357 |
| 3 | 0.342 | 0.338–0.351 |
| 19 | 0.437 | 0.430–0.474 |

The benchmark uses the same statevector kernel as `suite_vqe`; it is a
local diagnostic, not part of the end-to-end VQE timing.
