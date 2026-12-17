# vehicle-routing-alns

Vehicle routing with time windows (VRPTW) in C++20: construction heuristics, local search and adaptive large
neighbourhood search, benchmarked on Solomon's instances against Google OR-Tools and the best-known solutions.

Work in progress. The plan is in [`docs/plan.md`](docs/plan.md). In place so far:

- **M1:** instance reader, solution checker, command-line tool, tests and CI.
- **M2:** Clarke–Wright savings and Solomon I1 construction, and a granular local search (relocate, Or-opt, swap,
  2-opt*) built on O(1) segment checks.
- **M3:** adaptive large neighbourhood search with a fleet-reduction phase. In 10 seconds per instance it uses
  413 trucks against 405 in the best-known solutions, and is 1.5% above best-known distance where the fleet matches.

Results are in [`results/README.md`](results/README.md). The comparison with OR-Tools comes in M4.

## How to run

```bash
data/get_solomon.sh                     # 56 Solomon instances + 49 SINTEF best-known solutions, checksummed
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
build/dev/vrp info data/solomon/instances/r101.txt
build/dev/vrp evaluate data/solomon/instances/c101.txt tests/data/c101.sintef.sol
build/dev/vrp solve data/solomon/instances/r101.txt --time 10 --out r101.sol
```

`vrp solve` methods: `savings`, `i1` (best of eight Solomon I1 settings), `savings-ls` / `i1-ls`, which add the
local search, and `alns` (the default), which starts from `i1-ls` and runs for `--time` seconds or `--iterations`
iterations. `--history file.csv` saves each new best solution with its time, for convergence plots. For the results tables and benchmarks, use the optimised build:

```bash
cmake --preset release && cmake --build --preset release
python3 scripts/run_construction.py      # writes results/construction.csv and prints the table
python3 scripts/run_experiments.py --methods alns --time 10 --out results/alns_10s.csv
build/release/bench/vrp_bench            # move-check and local search benchmarks
```

Requires CMake 3.24+, Ninja and a C++20 compiler (tested with GCC 13 and Clang 18). GoogleTest and Google Benchmark are fetched by CMake.

## Checking solutions

`vrp evaluate` checks every constraint of the model in `docs/plan.md`: each customer visited once, fleet size,
capacity, time windows (a truck that arrives early waits) and the return to the depot before it closes. Distances
are Euclidean in double precision, the convention of the SINTEF best-known table. All 49 SINTEF solution files
evaluate as feasible with exactly the published vehicle count and distance. `--truncate` switches to the CVRPLIB
convention (each arc truncated to one decimal), under which the same C101 routes cost 827.3 instead of 828.94.
