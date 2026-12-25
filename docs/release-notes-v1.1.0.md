# v1.1.0

Adds lower bounds: a branch-and-price in C++20 with HiGHS that proves how far the ALNS plans can still be from
optimal.

## Results (all 56 Solomon instances)

- 20 instances proven optimal at the best-known fleet (all of C1, 4 of C2, R101, R102, R103, R105, RC101, RC102,
  RC105); each optimum equals the SINTEF best-known value.
- The best-known fleet is proven minimal on 29 instances.
- On the 20 proven optima, 87 of 93 thirty-second ALNS runs reach the optimum; the worst is 0.27% above it.
- Subset-row cuts take the root gap from 1.25% to 0.20% on average where the root finishes (RC1: 6.3% to 0.01%).
- Limitation: on the wide-window classes R2 and RC2 the root does not finish in 120 s, so their bounds are weak or
  missing.

## What's in it

- `vrp bound`: fleet bound (`--objective vehicles`) or distance bound with at most K trucks (`--fleet K`), from an
  ALNS plan or a solution file; root-only mode; CSV output.
- Column generation over a set-covering master in HiGHS 1.11, ng-route labelling for the pricing with a heuristic
  pass first, Lagrangian and Farley bounds, subset-row cuts at the root, branching on the number of trucks and then
  on arc flows, best-bound search and a restricted-master MIP heuristic.
- 22 new tests, including pricing against full route enumeration and the branch-and-price against a brute-force
  set-partitioning optimum.
- CI: a macOS job, branch-and-price smoke runs; `data/get_solomon.sh` works on macOS.
- `scripts/run_bounds.py`, `results/bounds.csv` and the write-up in `docs/branch-and-price.md`.
