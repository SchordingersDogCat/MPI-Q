# Evaluation figures and source data

Install the Python dependencies before running the figure scripts:

```sh
python3 -m venv .venv
. .venv/bin/activate
python3 -m pip install -r requirements.txt
```

- `figures/fig_architecture.pdf` and `figures/fig_rank_communicator.pdf` —
  original vector figures for Figures 1–2.
- `figures/fig_communication.py` — Figure 3; reads
  `figures/source_data/latency_compare.csv` and `collectives_compare.csv`.
- `figures/fig_standard_scaling.py` — Figure 4; reads
  `results/standard_scaling/` and writes the weak/strong scaling figure.
- `figures/fig_apps_composition.py` — Figure 5; reads
  `results/standard_suite/fig_apps_composition.csv` and writes the
  application-latency composition figure.
- `figures/plot_style.py` — shared Nature-style typography and accessible
  palette for the quantitative figures.
- `figures/source_data/` — communication, backend, mock-device, GHZ, Qiskit Aer,
  and environment source data retained for the SPE study.
- `figures/source/Figure+2.pptx` — editable PowerPoint source for Figure 2 with
  the corrected lifecycle wording; the manuscript embeds the fully font-embedded
  vector PDF `figures/fig_rank_communicator.pdf` (PowerPoint export can alter
  the original layout, so the PDF is authoritative).
- `scripts/audit_panel_alignment.py` — helper used by the communication figure.

The standard-scaling, four-application, functional, and multi-host results are
under `results/`; see `results/README.md` and `docs/REPRODUCE.md`.
