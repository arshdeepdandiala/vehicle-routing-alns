# vehicle-routing-alns

Vehicle routing with time windows (VRPTW) in C++20: construction heuristics, local search and an adaptive large
neighbourhood search (ALNS), tested on Solomon's 56 benchmark instances against Google OR-Tools and the
best-known published solutions.

**Result:** in 30 seconds per instance the ALNS uses 409.8 trucks on average across the 56 instances, against 405 in
the best-known solutions and 436 for OR-Tools at the same time limit. It is at least as good as OR-Tools on every
instance.

## Business problem

A regional distributor delivers from one depot to about 100 stores a day. Each store has a delivery window and an
unloading time, and each truck has a capacity. A dispatcher builds the routes with a simple rule, close to the
classic savings method, and adds trucks when windows can't be met. Trucks are the big cost (a driver and a vehicle
for the day), kilometres the smaller one. The question is how many trucks and kilometres a good search saves, and
how close a search written by hand gets to the best published routes and to an industry solver.

The data is public: Solomon's 56 instances of 100 customers in six classes (clustered C, random R and mixed RC; type 1
has tight windows and short routes, type 2 wide windows and long routes), with best-known solutions from SINTEF.
`data/get_solomon.sh` downloads them and checks their SHA-256 sums. No company data is used.

## Formulation

Fleet size first, then distance, as in the published best-known table. With $x_{ijk}$ = 1 if truck $k$ drives from
$i$ to $j$, and $w_{ik}$ the time truck $k$ starts serving $i$:

```math
\min\ \ \alpha \sum_{k} \sum_{j \in N} x_{0jk} \;+\; \sum_{k} \sum_{i,j} c_{ij}\, x_{ijk}, \qquad \alpha \gg \textstyle\sum c_{ij}
```

subject to visiting each customer once, flow conservation, truck capacity
$\sum_i q_i \sum_j x_{ijk} \le Q$, the time link $w_{ik} + s_i + t_{ij} - w_{jk} \le M_{ij}(1 - x_{ijk})$ and the
windows $e_i \le w_{ik} \le l_i$ (a truck that arrives early waits). The full model, with the tight big-M, is in
[`docs/plan.md`](docs/plan.md). The repo solves it with heuristics, not a MIP solver: the model defines what
`vrp evaluate` checks, and every reported solution passes that check.

## Approach

1. **Constant-time move checks.** Each route keeps cached segment summaries (load, distance, duration, time warp, earliest
   and latest start) in the style of Vidal et al. (2013). Whether inserting a customer or joining two route pieces is
   feasible takes three segment joins instead of a walk along the route: 6 to 14 times faster in the benchmarks.
2. **Construction baselines.** Clarke–Wright savings (the dispatcher's rule) and Solomon's I1 insertion (best of
   eight parameter settings).
3. **Local search.** Relocate, Or-opt, swap and 2-opt* over each customer's 20 nearest neighbours, first
   improvement.
4. **ALNS.** Each iteration removes 5 to 30 customers (random, worst, Shaw-related or a whole route) and puts them
   back by greedy, regret-2 or regret-3 insertion. Operators that lead to good solutions get picked more often, and
   simulated annealing decides which new solutions to keep. The first half of the time is a fleet phase: take out
   the smallest route and search with one truck fewer until every customer fits again.
5. **Baselines and checks.** OR-Tools 9.15 at the same 30 seconds and the same fleet-first objective, I1 plus local
   search, and savings. 65 GoogleTest tests run under AddressSanitizer and UndefinedBehaviorSanitizer with GCC and
   Clang in CI.

## Results

All 56 instances, 30 seconds each, ALNS as the mean of 5 seeds. Full tables, charts and commands are in
[`results/README.md`](results/README.md).

| Method | Trucks | Distance gap to best-known* |
|---|---|---|
| Best-known (SINTEF) | 405 | 0% |
| **ALNS, mean of 5 seeds** | **409.8** | **0.9%** |
| ALNS, best of 5 seeds | 406 | 0.3% |
| OR-Tools, 30 s | 436 | 3.2% |
| Solomon I1 + local search | 456 | |
| Clarke–Wright savings | 740 | |

*Over the runs that use the best-known number of trucks.

![Extra trucks per instance compared with the best-known solutions, by class](results/trucks_by_class.svg)

- The ALNS matches the best-known fleet on all clustered instances and is closest to it on the hard tight-window
  classes (R1 and RC1), where OR-Tools uses about one to two extra trucks per instance.
- Best of 5 seeds reaches the best-known fleet on 55 of 56 instances (RC105 needs one more truck).
- **In money**, reading each instance as a day and at the costs below, the ALNS needs 0.82 fewer trucks and 55 fewer
  km a day than I1 plus local search: about $83,000 a year. Against the savings rule the gap is 5.9 trucks a day
  (about $549,000 a year), but that rule is weak on time windows, so the smaller figure is the fair one.

## Sensitivity

- **Time and seeds.** Most trucks go in the first 2 seconds (456 to 410.6 on average); the last 28 seconds remove
  less than one more. The 5 seeds land between 407 and 413 trucks, so running seeds in parallel helps more than
  running one seed longer.

  ![Trucks used over all 56 instances as the search runs](results/convergence.svg)

- **Which parts matter.** Switching one part off at a time on the 20 R1 and RC1 instances (3 seeds, 5 seconds):
  regret repair is worth 7 trucks and the fleet phase 4. No single removal operator, and not the local search, makes
  a difference beyond the spread between seeds.
- **Cost assumptions.** The yearly saving against I1 plus local search at other truck and km costs (250 days):

  | Truck per day \\ per km | $0.60 | $0.80 | $1.00 |
  |---|---|---|---|
  | $250 | $60,000 | $63,000 | $65,000 |
  | $350 | $80,000 | $83,000 | $86,000 |
  | $450 | $101,000 | $104,000 | $107,000 |

  The truck cost drives the answer: almost all of the saving is trucks, not kilometres.

## Limitations

- Solomon instances are 100 customers, one depot and identical trucks, with Euclidean distances. Real networks
  have road travel times, traffic, driver hours and mixed fleets; none of these is modelled.
- Fleet-first is the benchmark convention. A business might trade a truck for shorter days, which needs a cost-based
  objective instead.
- The dollar figures use generic, stated costs and read one instance as one day. They show the size of the effect,
  not a forecast for any company.
- OR-Tools ran with one standard setting (cheapest insertion, then guided local search). Tuned settings or more
  time would likely close part of the gap.
- 30-second runs on a shared 4-core cloud machine; timings move by about 30% between runs, so read the trucks and
  distances, not the milliseconds.

## How to run

```bash
data/get_solomon.sh                     # 56 Solomon instances + SINTEF best-known solutions, checksummed
cmake --preset dev && cmake --build --preset dev && ctest --preset dev     # Debug + sanitizers, 65 tests
cmake --preset release && cmake --build --preset release
build/release/vrp solve data/solomon/instances/r101.txt --time 10 --out r101.sol
build/release/vrp evaluate data/solomon/instances/r101.txt r101.sol
```

`vrp solve` methods: `savings`, `i1`, `savings-ls`, `i1-ls` and `alns` (the default; `--time` seconds or
`--iterations`, `--seed`, `--history file.csv` for the convergence curve, `--disable shaw,ls,...` to switch parts
off). `vrp evaluate` checks every constraint of the model and prints trucks and distance; `--truncate` uses the
CVRPLIB distance convention instead of SINTEF's.

Experiments (52 minutes on 4 cores in all; the exact commands are in [`results/README.md`](results/README.md)):

```bash
python3 scripts/run_construction.py                                   # construction baselines
python3 scripts/run_experiments.py --methods alns --seeds 5 --time 30 --history /tmp/h --out results/alns_30s.csv
pip install -r scripts/requirements.txt && python3 scripts/ortools_baseline.py --time 30
python3 scripts/run_experiments.py --ablation --seeds 3 --time 5 --instances ... --out results/ablation_5s.csv
python3 scripts/plots.py --ortools results/ortools_30s.csv
build/release/bench/vrp_bench                                         # move-check benchmarks
```

Requires CMake 3.24+, Ninja and a C++20 compiler (tested with GCC 13 and Clang 18). GoogleTest and Google Benchmark
are fetched by CMake; OR-Tools is needed only for its baseline script.

## Layout

```
include/vrp, src/   instance reader, evaluator, segments, construction, local search, ALNS
apps/vrp_cli.cpp    the vrp command (info, evaluate, solve)
tests/              GoogleTest suites and small fixtures
bench/              Google Benchmark move-check and local search benchmarks
scripts/            experiment runner, OR-Tools baseline, charts
results/            CSVs, charts and the full results write-up
docs/plan.md        the plan, formulation and targets
```

## Licence

MIT. Solomon's instances and SINTEF's best-known solutions belong to their authors. They are downloaded from a
pinned, MIT-licensed collection; only the few small fixtures in `tests/data` are kept in this repo.
