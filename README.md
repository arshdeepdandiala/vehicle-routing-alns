# vehicle-routing-alns

[![CI](https://github.com/arshdeepdandiala/vehicle-routing-alns/actions/workflows/ci.yml/badge.svg)](https://github.com/arshdeepdandiala/vehicle-routing-alns/actions/workflows/ci.yml)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)](https://en.cppreference.com/w/cpp/20)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)

Route delivery trucks to about 100 stores a day, each with a delivery window, using as few trucks as possible and
then as few kilometres, with a search written from scratch in C++20. The project measures how close that search gets
to the best published routes and to Google OR-Tools in the same time, and which parts of the search earn the result.

> **Result (v1.0):** in 30 seconds per instance the search uses **409.8 trucks** across the 56 Solomon benchmark
> instances, against **405** in the best published solutions and **436 for Google OR-Tools** at the same time limit.
> On the mean of 5 seeds it is at least as good as OR-Tools on every instance, and it needs 0.82 fewer trucks and 55 fewer km a day than a
> good construction heuristic: about **$83,000 a year** at stated, generic costs.
>
> **v1.1, how far from optimal:** a branch-and-price written for this repo proves **20 of the 56 instances optimal**
> and the best-known fleet **minimal on 29**. On the 20 proven optima, **87 of 93** ALNS runs reach the optimum and
> the worst is **0.27%** above it. The wide-window instances are still out of its reach (section 4.5).

## 1. Business problem

A regional distributor delivers from one depot to about 100 stores a day. Each store has a delivery window (the dock
is open 6 to 9 AM, say) and an unloading time, and each truck has a capacity. A dispatcher builds the routes with a
simple rule, close to the classic savings method, and adds trucks when windows can't be met.

Trucks are the big cost: a driver and a vehicle for the day. Kilometres are the smaller one. The question is how many
trucks and kilometres a good search saves, and how close a search written by hand gets to the best published routes
and to an industry solver in the same time budget.

## 2. Mathematical formulation

Vehicle routing with time windows (VRPTW), fleet size first and then distance, the convention of the published
best-known solutions.

### Data

Public Solomon VRPTW instances: 56 instances of 100 customers in six classes, clustered (C1, C2), random (R1, R2) and
mixed (RC1, RC2). Type 1 has tight windows and short routes, type 2 wide windows and long routes. Best-known solutions
are from SINTEF. `data/get_solomon.sh` downloads them from a pinned, MIT-licensed collection and checks their SHA-256
sums. No company data is used.

### Sets and indices

| Symbol | Meaning |
|---|---|
| $N = \{1,\dots,n\}$ | customers (stores), $n = 100$ |
| $0$, $n+1$ | the depot, as start and as return |
| $K$ | trucks (25 identical trucks in every Solomon instance) |

### Parameters

| Symbol | Meaning | Unit |
|---|---|---|
| $c_{ij}$, $t_{ij}$ | travel distance and time, Euclidean, unrounded ($t_{ij} = c_{ij}$) | distance units |
| $q_i$, $Q$ | demand of customer $i$; truck capacity | units of load |
| $[e_i, l_i]$ | time window for the start of service at $i$ | time units |
| $s_i$ | service (unloading) time at $i$ | time units |
| $M_{ij}$ | $\max(0,\ l_i + s_i + t_{ij} - e_j)$, the tight big-M for the time link | time units |
| $\alpha$ | cost of a truck, larger than any total distance | distance units |

### Decision variables

| Symbol | Meaning |
|---|---|
| $x_{ijk} \in \{0,1\}$ | 1 if truck $k$ drives from $i$ to $j$ |
| $w_{ik} \ge 0$ | time truck $k$ starts serving $i$ |

### Model

```math
\min\ \ \alpha \sum_{k} \sum_{j \in N} x_{0jk} \;+\; \sum_{k} \sum_{i,j} c_{ij}\, x_{ijk}
```

```math
\begin{aligned}
&\text{(1) Visit once} && \textstyle\sum_k \sum_j x_{ijk} = 1 && \forall i \in N \\
&\text{(2) Flow} && \textstyle\sum_j x_{0jk} = \sum_i x_{i,n+1,k} \le 1,\quad \sum_i x_{ihk} = \sum_j x_{hjk} && \forall k,\ h \in N \\
&\text{(3) Capacity} && \textstyle\sum_i q_i \sum_j x_{ijk} \le Q && \forall k \\
&\text{(4) Time link} && w_{ik} + s_i + t_{ij} - w_{jk} \le M_{ij}(1 - x_{ijk}) && \forall i, j, k \\
&\text{(5) Windows} && e_i \le w_{ik} \le l_i && \forall i, k
\end{aligned}
```

A truck that arrives early waits. Constraint (4) also removes subtours. The repo solves the model with heuristics,
not a MIP solver: the model defines what `vrp evaluate` checks, and every reported solution passes that check. All 49
SINTEF best-known solution files evaluate as feasible with exactly the published trucks and distance.

### Baseline (current practice)

Clarke–Wright savings with time-window checks on each merge: the dispatcher's rule. Solomon's I1 insertion (best of
eight parameter settings) plus local search is the stronger construction baseline, and OR-Tools at the same time
limit is the industry baseline.

### Modelling choices

- Fleet first, then distance, because trucks are the big cost and the published best-known table ranks that way.
- Distances in double precision, the SINTEF convention; `--truncate` switches to the CVRPLIB one-decimal convention.
- Search in 30 seconds per instance, a budget a dispatcher could run every morning.

### Scope guard

Out of scope: multiple depots, pickup and delivery, split deliveries, mixed fleets, stochastic travel times and the
200 to 1,000 customer Gehring–Homberger instances.

## 3. Approach and solver choice

A MIP solver proves optimality on small instances but does not reach 100 customers with tight windows in seconds, so
the repo writes the search itself, in C++, fast enough to run thousands of moves per millisecond.

- **Constant-time move checks.** Each route keeps cached segment summaries (load, distance, duration, time warp,
  earliest and latest start), in the style of Vidal et al. (2013). Whether inserting a customer or joining two route
  pieces is feasible takes three segment joins instead of a walk along the route: 6 to 14 times faster in the
  benchmarks.
- **Construction.** Clarke–Wright savings and Solomon I1.
- **Local search.** Relocate, Or-opt, swap and 2-opt* over each customer's 20 nearest neighbours, first improvement.
- **Adaptive large neighbourhood search (ALNS).** Each iteration removes 5 to 30 customers (random, worst,
  Shaw-related or a whole route) and puts them back by greedy, regret-2 or regret-3 insertion. Operators that lead to
  good solutions get picked more often, and simulated annealing decides which new solutions to keep. The first half
  of the time is a fleet phase: take out the smallest route and search with one truck fewer until every customer fits
  again.
- **Branch-and-price lower bounds (v1.1).** Column generation over whole routes with HiGHS as the LP solver, a
  labelling algorithm for the pricing (ng-routes), subset-row cuts at the root, and branching on the number of trucks
  and then on arcs. It proves how far any plan can still be from optimal. Design and reasoning:
  [`docs/branch-and-price.md`](docs/branch-and-price.md).
- **OR-Tools baseline.** OR-Tools 9.15 routing solver (parallel cheapest insertion, then guided local search) with the
  same fleet-first objective, from a Python script; its solutions go through the same `vrp evaluate` check.
- **Quality.** 87 GoogleTest tests under AddressSanitizer and UndefinedBehaviorSanitizer with GCC, Clang and Apple
  Clang, clang-format and Google Benchmark in CI. The branch-and-price is tested against brute force: every route
  enumerated for the pricing, and a set-partitioning dynamic program over all customer subsets for the optimum.

## 4. Results

### 4.1 Trucks and distance against OR-Tools and the best-known solutions

All 56 instances, 30 seconds each, the ALNS as the mean of 5 seeds. Full tables and commands are in
[`results/README.md`](results/README.md).

| Method | Trucks | Distance gap to best-known* |
|---|---|---|
| Best-known (SINTEF) | 405 | 0% |
| **ALNS, mean of 5 seeds** | **409.8** | **0.9%** |
| ALNS, best of 5 seeds | 406 | 0.3% |
| OR-Tools, 30 s | 436 | 3.2% |
| Solomon I1 + local search | 456 | |
| Clarke–Wright savings | 740† | |

*Over the runs that use the best-known number of trucks. These are different instance sets for the two methods,
since OR-Tools reaches the best-known fleet on only 31 instances (none in RC1). On those same 31 instances the ALNS
gap is **0.7%** against 3.2% for OR-Tools.
†Infeasible on R101, where it needs 31 trucks and the fleet has 25. It is kept as the dispatcher's rule, not as a
plan anyone could run that day.

![Extra trucks per instance compared with the best-known solutions, by class](results/trucks_by_class.svg)

- The ALNS matches the best-known fleet on all clustered instances and is closest to it on the hard tight-window
  classes (R1 and RC1), where OR-Tools uses about one to two extra trucks per instance.
- Best of 5 seeds reaches the best-known fleet on 55 of 56 instances (RC105 needs one more truck).

### 4.2 What it is worth

Reading each instance as one day of deliveries, with one distance unit as one kilometre, $350 per truck per day,
$0.80 per km and 250 delivery days a year (generic, stated assumptions, not company data):

| Compared with | Trucks saved per day | Km saved per day | Saving per year |
|---|---|---|---|
| Clarke–Wright savings† | 5.90 | 167 | $549,000 |
| Solomon I1 + local search | 0.82 | 55 | $83,000 |
| OR-Tools, 30 s | 0.47 | 10 | $43,000 |

The savings rule is weak on time windows (13.2 trucks a day where 7.3 are enough, and over the fleet on R101), so
the fair headline is the middle row. Read as days, the type-2 instances are long (their horizons run to 1,000 to
3,400 time units), but most of the trucks saved come from the type-1 classes R1 and RC1, so the middle row holds up.

### 4.5 How far from optimal: branch-and-price lower bounds

The table above compares the ALNS with the best *published* plans, which are themselves heuristic for most
instances. A lower bound answers the real question: how much better could any plan be? `vrp bound` computes two,
starting from a 10-second ALNS plan: the fewest trucks any plan needs (60 s), and the shortest distance with the
best-known number of trucks (120 s). Full tables, per instance: [`results/README.md`](results/README.md#v11-branch-and-price-lower-bounds).

| Class | Instances | Fleet proven minimal | Distance proven optimal | Root gap without cuts → with cuts* | Gap left to the bound† |
|---|---|---|---|---|---|
| C1 | 9 | 9 | 9 | 0.00% → 0.00% | 0.00% |
| C2 | 8 | 8 | 4 | 0.00% → 0.00% | 2.38% |
| R1 | 12 | 4 | 4 | 1.38% → 0.60% | 0.70% |
| R2 | 11 | 4 | 0 | root does not finish | 12.8% (weak bound) |
| RC1 | 8 | 4 | 3 | 6.34% → 0.01% | 1.08% |
| RC2 | 8 | 0 | 0 | root does not finish | 8.4% (weak bound) |
| **All** | **56** | **29** | **20** | **1.25% → 0.20%** | |

*Over the 24 instances whose root finished. †Between the best plan known (ours or SINTEF's) and the final bound,
over the instances with a bound.

- **Where it proves optimality, the ALNS is already there.** On the 20 proven optima, 87 of the 93 thirty-second
  ALNS runs with the right fleet reach the optimum; the mean gap is 0.01% and the worst 0.27% (R1). Every proven
  optimum equals the SINTEF best-known value, so those published plans are optimal at their fleet too.
- **Subset-row cuts make the difference on tight windows.** They cut the root gap from 1.25% to 0.20%; on RC1, from
  6.3% to almost nothing, which is what lets RC101, RC102 and RC105 close in under a minute.
- **On R1 and RC1 the rest is a real but small gap.** Where bounds exist the best plans are 0.7% (R1) and 1.1% (RC1)
  above them: an upper limit on what a better search could still save there.
- **Wide windows (type 2) are where it fails.** Routes there have 30 to 100 stops, and the labelling does not finish
  the root in 120 seconds on any R2 or RC2 instance; their bounds are weak or missing, and the 8 to 13% gaps say
  more about the bound than about the plans. Section 7 of the design doc lists what would fix it.

## 5. Sensitivity and scenario analysis

**Time and seeds.** Most trucks go in the first 2 seconds (456 to 410.6 on average); the last 28 seconds remove less
than one more. The 5 seeds land between 407 and 413 trucks, so running seeds in parallel helps more than running one
seed longer.

![Trucks used over all 56 instances as the search runs](results/convergence.svg)

**Which parts matter.** Switching one part off at a time on the 20 R1 and RC1 instances (3 seeds, 5 seconds):
regret repair is worth 7 trucks and the fleet phase 4. No single removal operator, and not the local search, makes a
difference beyond the spread between seeds.

| Variant | Mean trucks (best-known 235) |
|---|---|
| Full ALNS | 241.7 |
| No regret repair (greedy only) | 248.7 |
| No fleet phase | 246.0 |
| No local search | 241.3 |
| Any one removal operator off | 241.0 to 242.0 |

**Cost assumptions.** Yearly saving against I1 plus local search at other costs:

| Truck per day | $0.60 per km | $0.80 per km | $1.00 per km |
|---|---|---|---|
| $250 | $60,000 | $63,000 | $65,000 |
| $350 | $80,000 | $83,000 | $86,000 |
| $450 | $101,000 | $104,000 | $107,000 |

Almost all of the saving is trucks, so the truck cost drives the answer.

## 6. Limitations and next steps

- Solomon instances have 100 customers, one depot, identical trucks and Euclidean distances. Real networks have road
  travel times, traffic, driver hours and mixed fleets; none of these is modelled.
- Fleet first is the benchmark convention. A business might trade a truck for shorter days, which needs a cost-based
  objective.
- The dollar figures use generic, stated costs and read one instance as one day. They show the size of the effect,
  not a forecast for any company.
- OR-Tools ran with one standard setting. Tuned settings or more time would likely close part of the gap.
- Timings come from a shared 4-core cloud machine and move by about 30% between runs; read the trucks and distances,
  not the milliseconds.
- The branch-and-price proves optimality on 20 instances and gives no useful bound on the wide-window classes R2 and
  RC2: its forward labelling is too slow when routes have dozens of stops. Bidirectional labelling, completion
  bounds and limited-memory cuts are the known fixes ([`docs/branch-and-price.md`](docs/branch-and-price.md#8-limitations)).
- Next steps: the Gehring–Homberger instances (200 to 1,000 customers) as a scale test, and a cost-based objective.

## 7. How to run

```bash
git clone https://github.com/arshdeepdandiala/vehicle-routing-alns
cd vehicle-routing-alns
data/get_solomon.sh                     # 56 Solomon instances + SINTEF best-known solutions, checksummed

cmake --preset dev && cmake --build --preset dev && ctest --preset dev     # Debug + sanitizers, 87 tests
cmake --preset release && cmake --build --preset release                   # optimised build

build/release/vrp solve data/solomon/instances/r101.txt --time 10 --out r101.sol
build/release/vrp evaluate data/solomon/instances/r101.txt r101.sol
build/release/vrp bound data/solomon/instances/r101.txt --start r101.sol    # lower bound; R101 is proven optimal

# Experiments (52 minutes on 4 cores in all; exact commands in results/README.md)
python3 scripts/run_construction.py                                   # construction baselines
python3 scripts/run_experiments.py --methods alns --seeds 5 --time 30 --history /tmp/h --out results/alns_30s.csv
pip install -r scripts/requirements.txt && python3 scripts/ortools_baseline.py --time 30
python3 scripts/plots.py --ortools results/ortools_30s.csv            # the two charts
build/release/bench/vrp_bench                                         # move-check benchmarks
python3 scripts/run_bounds.py --jobs 3                                # branch-and-price bounds, about 60 minutes
```

`vrp solve` methods: `savings`, `i1`, `savings-ls`, `i1-ls` and `alns` (the default; `--time` or `--iterations`,
`--seed`, `--history file.csv` for the convergence curve, `--disable shaw,ls,...` to switch parts off). `vrp bound`
options: `--objective distance|vehicles`, `--fleet K`, `--time`, `--start file` or `--alns-time`, `--root-only`,
`--ng`, `--csv`. Requires CMake 3.24+, Ninja and a C++20 compiler (tested with GCC 13, Clang 18 and Apple Clang).
HiGHS 1.11, GoogleTest and Google Benchmark are fetched by CMake; OR-Tools is needed only for its baseline script.

## Related projects

Sister repos: [demand-forecast-replenishment](https://github.com/arshdeepdandiala/demand-forecast-replenishment),
[inventory-optimization](https://github.com/arshdeepdandiala/inventory-optimization),
[supplier-allocation-milp](https://github.com/arshdeepdandiala/supplier-allocation-milp),
[capacitated-lot-sizing](https://github.com/arshdeepdandiala/capacitated-lot-sizing), and the capstone that joins the
supply chain repos, [supply-chain-decision-app](https://github.com/arshdeepdandiala/supply-chain-decision-app). Portfolio and case studies:
[arshdeepsingh.ca](https://arshdeepsingh.ca).
