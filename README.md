# vehicle-routing-alns

Vehicle routing with time windows (VRPTW) in C++20: construction heuristics, local search and adaptive large
neighbourhood search, benchmarked on Solomon's instances against Google OR-Tools and the best-known solutions.

Work in progress. The plan is in [`docs/plan.md`](docs/plan.md). Milestone M1 (instance reader, solution checker,
command-line tool, tests and CI) is in place; the solvers come in M2 and M3.

## How to run

```bash
data/get_solomon.sh                     # 56 Solomon instances + 49 SINTEF best-known solutions, checksummed
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
build/dev/vrp info data/solomon/instances/r101.txt
build/dev/vrp evaluate data/solomon/instances/c101.txt tests/data/c101.sintef.sol
```

Requires CMake 3.24+, Ninja and a C++20 compiler (tested with GCC 13 and Clang 18). GoogleTest is fetched by CMake.

## Checking solutions

`vrp evaluate` checks every constraint of the model in `docs/plan.md`: each customer visited once, fleet size,
capacity, time windows (a truck that arrives early waits) and the return to the depot before it closes. Distances
are Euclidean in double precision, the convention of the SINTEF best-known table. All 49 SINTEF solution files
evaluate as feasible with exactly the published vehicle count and distance. `--truncate` switches to the CVRPLIB
convention (each arc truncated to one decimal), under which the same C101 routes cost 827.3 instead of 828.94.
