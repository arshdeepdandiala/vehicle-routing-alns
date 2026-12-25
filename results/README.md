# Results

## M4: 30-second runs, OR-Tools and an ablation

The full experiment takes 52 minutes on 4 cores (Release build):

```bash
python3 scripts/run_experiments.py --methods alns --seeds 5 --time 30 --jobs 4 \
    --history /tmp/history --out results/alns_30s.csv               # 35 min, also writes alns_30s_history.csv
pip install -r scripts/requirements.txt
python3 scripts/ortools_baseline.py --time 30 --jobs 4 --out results/ortools_30s.csv   # 7 min
python3 scripts/run_experiments.py --ablation --seeds 3 --time 5 --jobs 4 \
    --instances R101,R102,R103,R104,R105,R106,R107,R108,R109,R110,R111,R112,RC101,RC102,RC103,RC104,RC105,RC106,RC107,RC108 \
    --out results/ablation_5s.csv                                   # 10 min
python3 scripts/plots.py --ortools results/ortools_30s.csv          # the two charts
```

### ALNS against OR-Tools and the best-known solutions, 30 seconds per instance

ALNS: mean of seeds 1 to 5 ([`alns_30s.csv`](alns_30s.csv)). OR-Tools 9.15 routing solver: parallel cheapest
insertion, then guided local search, with the same fleet-first objective (a truck costs 10,000 distance units),
one run ([`ortools_30s.csv`](ortools_30s.csv)). Every solution of both was checked by `vrp evaluate`; none is
infeasible.

| Class | Best-known trucks | ALNS trucks | OR-Tools trucks | ALNS distance gap* | OR-Tools distance gap* |
|---|---|---|---|---|---|
| C1 | 10.00 | 10.00 | 10.00 | 0.0% | 2.4% |
| C2 | 3.00 | 3.00 | 3.00 | 0.0% | 0.7% |
| R1 | 11.92 | 12.12 | 12.83 | 0.6% | 0.2% |
| R2 | 2.73 | 2.76 | 3.09 | 1.9% | 4.1% |
| RC1 | 11.50 | 11.75 | 13.25 | 0.3% | n/a |
| RC2 | 3.25 | 3.25 | 3.50 | 2.1% | 7.3% |
| **All 56** | **405** | **409.8** | **436** | **0.9%** | **3.2%** |

Trucks are the mean per instance in the class (the total for All). *Distance gap to best-known, over the runs that
use the best-known number of trucks: 256 of 280 ALNS runs, 31 of 56 OR-Tools runs (none in RC1). Those are
different instance sets; on the 31 instances where OR-Tools reaches the best-known fleet, the ALNS gap is 0.66% (155
runs) against 3.2%. Per-class
summaries with distances are printed by the scripts.

![Extra trucks per instance compared with the best-known solutions, by class](trucks_by_class.svg)

What this shows:

- **The ALNS uses 409.8 trucks on average, against 405 best-known and 436 for OR-Tools.** On the mean of 5 seeds
  it is at least as good as OR-Tools on every one of the 56 instances (fewer trucks or the same trucks and less
  distance on 46, the same solution value on 10), and so is every single run but one (R201 seed 2, 0.12 longer with
  the same 4 trucks), so the plan's OR-Tools target holds everywhere. OR-Tools matches the best-known fleet on all
  clustered instances; its weak spot is the tight-window RC1 class, where it uses 1.75 trucks too many per instance.
- **Seeds matter as much as seconds.** The five ALNS seeds use 407, 408, 409, 412 and 413 trucks in total. Taking
  the best of the five seeds per instance gives 406 trucks, the best-known fleet on 55 of 56 instances (RC105 uses
  14 instead of 13) and a mean distance gap of 0.3%.
- **The plan's targets:** best-known fleet on most type-1 instances (yes: 24.6 of 29 per seed on average); distance
  within 3% where the fleet matches (0.9%); fewer or equal trucks and less distance than OR-Tools at the same time
  limit (yes, on every instance).

![Trucks used over all 56 instances as the search runs](convergence.svg)

The convergence chart ([`alns_30s_history.csv`](alns_30s_history.csv)) shows where the time goes: the search starts at 456
trucks, is at 410.6 after 2 seconds, and the last 28 seconds remove less than one more truck on average. More time per run
helps less than more seeds, which run in parallel.

### Which parts of the ALNS matter

Each variant switches one part off (`vrp solve --disable ...`) and runs 5 seconds with 3 seeds on the 20 R1 and
RC1 instances, where fleet reduction is hardest ([`ablation_5s.csv`](ablation_5s.csv)). Best-known: 235 trucks.

| Variant | Trucks (3 seeds) | Mean trucks | Mean distance |
|---|---|---|---|
| Full ALNS | 242, 241, 242 | 241.7 | 25,666 |
| No regret repair (greedy only) | 249, 248, 249 | **248.7** | 25,673 |
| No fleet phase | 245, 246, 247 | **246.0** | 25,195 |
| No local search | 242, 240, 242 | 241.3 | 25,561 |
| No random removal | 241, 241, 243 | 241.7 | 25,631 |
| No worst removal | 241, 241, 241 | 241.0 | 25,769 |
| No Shaw removal | 241, 241, 244 | 242.0 | 25,680 |
| No route removal | 242, 241, 242 | 241.7 | 25,744 |

- **Regret repair is worth 7 trucks and the fleet phase 4** on these 20 instances, well outside the spread between
  seeds (3 trucks at most). Without the fleet phase the search spends its time on distance (lowest distance in the
  table) and keeps the extra trucks.
- **No single destroy operator matters on its own**, and neither does the local search: each change is within the
  spread between seeds. The operators overlap, so the adaptive weights move work to the others when one is off.
  The local search adds code and does not pay for itself at 5 seconds; it stays in because it costs no trucks, and
  this is reported rather than tuned away.

### What it is worth: trucks and kilometres per day

Read each instance as one day of deliveries to 100 stores from one depot, with one distance unit as one kilometre.
Generic, stated costs: **$350 per truck per day** (driver and vehicle) and **$0.80 per km** (fuel and wear),
250 delivery days a year. These are illustrative assumptions, not data from any company.

| Compared with | Trucks saved per day | Km saved per day | Saving per day | Saving per year |
|---|---|---|---|---|
| Clarke–Wright savings (the dispatcher rule) | 5.90 | 167 | $2,198 | $549,000 |
| Solomon I1 + local search (a good construction) | 0.82 | 55 | $333 | $83,000 |
| OR-Tools, 30 seconds | 0.47 | 10 | $172 | $43,000 |

The savings baseline is weak on time windows (13.2 trucks a day where 7.3 are enough, and over the 25-truck fleet
on R101), so the honest headline is the middle row: against a careful construction heuristic, the ALNS needs
about four fewer truck-days a week and saves $83,000 a year at these costs, in 30 seconds of computing per day.

## M3: adaptive large neighbourhood search (ALNS)

`scripts/run_experiments.py --methods alns --seeds 1 --time 10 --jobs 4` runs the ALNS for 10 seconds on each of the
56 instances, starting from I1 + local search (seed 1, Release build, 4 runs in parallel on 4 cores, about 2.5
minutes in all). Per-run results are in [`alns_10s.csv`](alns_10s.csv). These are first numbers with one seed; M4
runs 30 seconds with 5 seeds and adds OR-Tools.

| Class | Method | Vehicles (BKS) | Distance | Fleet = BKS | Gap where fleet = BKS | Infeasible | Time (s) |
|---|---|---|---|---|---|---|---|
| C1 | alns | 10.00 (10.00) | 828.4 | 9/9 | 0.0% | 0 | 90.05 |
| C2 | alns | 3.00 (3.00) | 589.9 | 8/8 | 0.0% | 0 | 80.08 |
| R1 | alns | 12.17 (11.92) | 1208.2 | 9/12 | 1.0% | 0 | 120.07 |
| R2 | alns | 2.91 (2.73) | 953.0 | 9/11 | 2.7% | 0 | 110.16 |
| RC1 | alns | 11.88 (11.50) | 1367.9 | 5/8 | 1.0% | 0 | 80.05 |
| RC2 | alns | 3.25 (3.25) | 1160.8 | 8/8 | 4.0% | 0 | 80.10 |
| All | alns | 413 (405) | 57385 | 48/56 | 1.5% | 0 | 560.51 |

Time is the total over the instances in the class.

What this shows:

- **The ALNS takes the fleet from 456 trucks (I1 + local search) to 413**, against 405 in the best-known
  solutions. It matches the best-known fleet on 48 of 56 instances; each of the other 8 (R103, R104, R112, R202,
  R211, RC101, RC105, RC106) uses one truck more.
- **Where the fleet matches, distance is 1.5% above best-known on average**, and exactly best-known on all of C1
  and C2. R101 reaches the best-known 19 trucks and 1650.80.
- The plan's targets were "match the best-known fleet on most type-1 instances" (23 of 29 here) and "within 3% on
  distance where the fleet matches" (1.5% overall). RC2 is the weak class at 4.0%: its long routes leave many
  ways to order the same customers, and 10 seconds is not enough to search them.
- The plan's M3 check holds: the ALNS beats I1 + local search on every class (fewer trucks on five, shorter routes
  on C1 with the same 10 trucks), and the same seed gives the same solution under an iteration budget.
- Runs with one truck more than best-known show distances below best-known (R211 is 10% shorter with 3 trucks
  instead of 2). That is the price of a truck under the fleet-first objective, not an error.

How it works, in short (details in [`docs/plan.md`](../docs/plan.md)):

- Each iteration removes 5 to 30 customers with one of four destroy operators (random, worst, Shaw-related, whole
  route) and puts them back with one of three repair operators (greedy, regret-2, regret-3), each checked in
  constant time with the segments from M2. Operators that lead to good solutions are picked more often.
- The first half of the budget is a fleet phase: take the best solution, remove its smallest route and search with
  one truck fewer until every customer fits again, then repeat. The second half shortens the routes.
- Acceptance is simulated annealing; promising candidates also get the M2 local search.
- About 6,000 iterations per second on these instances. With `--iterations` and no time limit, a run is exactly
  reproducible from its seed; with a time limit the result depends on machine speed.


## M2: construction and local search

`scripts/run_construction.py` runs each method once on all 56 Solomon instances (Release build, seed 1) and writes
[`construction.csv`](construction.csv). Vehicles is the mean per instance, with the best-known (BKS) mean in
brackets. The distance gap is only meaningful when the fleet matches the BKS, so it is reported on those instances
only.

| Class | Method | Vehicles (BKS) | Distance | Fleet = BKS | Gap where fleet = BKS | Infeasible | Time (s) |
|---|---|---|---|---|---|---|---|
| C1 | savings | 12.11 (10.00) | 954.9 | 0/9 | n/a | 0 | 0.01 |
| C1 | i1 | 10.00 (10.00) | 954.6 | 9/9 | 15.3% | 0 | 0.02 |
| C1 | savings-ls | 11.33 (10.00) | 883.5 | 0/9 | n/a | 0 | 0.03 |
| C1 | i1-ls | 10.00 (10.00) | 838.7 | 9/9 | 1.2% | 0 | 0.04 |
| C2 | savings | 5.50 (3.00) | 751.8 | 0/8 | n/a | 0 | 0.01 |
| C2 | i1 | 3.25 (3.00) | 698.4 | 6/8 | 12.5% | 0 | 0.03 |
| C2 | savings-ls | 4.00 (3.00) | 634.4 | 3/8 | 1.3% | 0 | 0.06 |
| C2 | i1-ls | 3.12 (3.00) | 606.3 | 7/8 | 1.9% | 0 | 0.07 |
| R1 | savings | 18.83 (11.92) | 1411.0 | 0/12 | n/a | 1 | 0.01 |
| R1 | i1 | 13.83 (11.92) | 1453.3 | 0/12 | n/a | 0 | 0.03 |
| R1 | savings-ls | 16.33 (11.92) | 1302.9 | 0/12 | n/a | 0 | 0.04 |
| R1 | i1-ls | 13.83 (11.92) | 1269.8 | 0/12 | n/a | 0 | 0.07 |
| R2 | savings | 10.91 (2.73) | 1060.8 | 0/11 | n/a | 0 | 0.01 |
| R2 | i1 | 3.18 (2.73) | 1332.1 | 6/11 | 50.2% | 0 | 0.06 |
| R2 | savings-ls | 9.36 (2.73) | 991.6 | 0/11 | n/a | 0 | 0.04 |
| R2 | i1-ls | 3.18 (2.73) | 1058.1 | 6/11 | 17.1% | 0 | 0.13 |
| RC1 | savings | 17.88 (11.50) | 1626.5 | 0/8 | n/a | 0 | 0.01 |
| RC1 | i1 | 13.50 (11.50) | 1608.3 | 0/8 | n/a | 0 | 0.02 |
| RC1 | savings-ls | 15.75 (11.50) | 1507.8 | 0/8 | n/a | 0 | 0.03 |
| RC1 | i1-ls | 13.50 (11.50) | 1437.9 | 0/8 | n/a | 0 | 0.05 |
| RC2 | savings | 12.25 (3.25) | 1316.9 | 0/8 | n/a | 0 | 0.01 |
| RC2 | i1 | 4.00 (3.25) | 1612.5 | 2/8 | 50.6% | 0 | 0.05 |
| RC2 | savings-ls | 10.38 (3.25) | 1188.5 | 0/8 | n/a | 0 | 0.04 |
| RC2 | i1-ls | 4.00 (3.25) | 1211.1 | 2/8 | 16.0% | 0 | 0.11 |
| All | savings | 740 (405) | 66758 | 0/56 | n/a | 1 | 0.06 |
| All | i1 | 457 (405) | 72039 | 23/56 | 26.7% | 0 | 0.21 |
| All | savings-ls | 642 (405) | 61140 | 3/56 | 1.3% | 0 | 0.24 |
| All | i1-ls | 456 (405) | 60467 | 24/56 | 6.6% | 0 | 0.47 |

For "All", vehicles and distance are totals over the 56 instances.

What this shows:

- **I1 + local search is the starting point for M3.** It uses 456 vehicles against 405 in the BKS (12.6% more),
  matches the BKS fleet on 24 of 56 instances, and is within 1.2% of the BKS distance on all of C1.
- **Savings is a weak baseline for time windows.** It ignores the fleet limit (R101 needs 31 trucks, the fleet
  has 25, so that one result is infeasible) and uses 83% more vehicles than the BKS. It stays in the tables as the
  "what a planner might do by hand" baseline the plan calls for.
- **The local search cuts distance but rarely removes a truck** (one in total from I1). Emptying a route usually
  takes several moves at once, and a first-improvement search that never accepts a worse solution cannot get
  there. Reducing the fleet is the job of the ALNS in M3.
- R1 and RC1 (tight windows, short routes) are the hardest: no method matches the BKS fleet on any of them yet.

## M2: move evaluation speed

`build/release/bench/vrp_bench` (Google Benchmark, Release, one core of an Intel Xeon at 2.3 GHz). Each check asks
whether inserting one customer at one position is feasible and what it costs. The segment version joins three
cached segments (route before, customer, route after) in constant time; the naive version copies the route and
simulates it from the depot.

```
Benchmark                          Time             CPU   Iterations UserCounters...
BM_InsertCheck_Segments/0       8.25 ns         8.24 ns    201227491 items_per_second=121.383M/s C101
BM_InsertCheck_Segments/1       5.75 ns         5.71 ns    185473725 items_per_second=174.986M/s R101
BM_InsertCheck_Segments/2       6.14 ns         6.09 ns    251196876 items_per_second=164.134M/s RC201
BM_InsertCheck_Naive/0          50.4 ns         50.3 ns     28334126 items_per_second=19.8874M/s C101
BM_InsertCheck_Naive/1          41.5 ns         41.2 ns     31119058 items_per_second=24.2781M/s R101
BM_InsertCheck_Naive/2          87.3 ns         87.1 ns     15657492 items_per_second=11.4769M/s RC201
BM_LocalSearch/0                1.61 ms         1.60 ms          884 moves/s=16.3481M/s C101
BM_LocalSearch/1                1.11 ms         1.10 ms         1395 moves/s=25.3182M/s R101
BM_LocalSearch/2                3.96 ms         3.92 ms          382 moves/s=10.3229M/s RC201
```

The segment check is 6 to 14 times faster here, and the gap grows with route length: RC201's routes (about 20
customers) gain the most, R101's (about 5) the least. Timings on a shared cloud machine move by about 30% between
runs, so read the ratios rather than the nanoseconds. A full local search from the I1 start takes 1 to 4 ms and
evaluates 10 to 25 million moves per second.

## v1.1: branch-and-price lower bounds

One pass over the 56 instances, 3 in parallel on a shared 4-core cloud machine (about 60 minutes):

```bash
python3 scripts/run_bounds.py --jobs 3              # writes results/bounds.csv and prints the tables below
python3 scripts/run_bounds.py --summary-only        # the tables again, from the committed CSV
```

Per instance: a 10-second ALNS plan (seed 1) is the starting plan, then `vrp bound --objective vehicles --time 60` and
`vrp bound --fleet K --time 120` with K the best-known fleet. Every bound was checked against the SINTEF table: none
is above a published plan. Method and reasoning: [`docs/branch-and-price.md`](../docs/branch-and-price.md). Time
limits are wall clock on a contended machine, so an instance near its limit may close or not from one run to the next.

### Fleet: can any plan use fewer trucks than the best-known?

| Class | Instances | Best-known trucks | Fleet lower bound | Best-known fleet proven minimal |
|---|---|---|---|---|
| C1 | 9 | 90 | 90 | 9/9 |
| C2 | 8 | 24 | 24 | 8/8 |
| R1 | 12 | 143 | 134 | 4/12 |
| R2 | 11 | 30 | 23 | 4/11 |
| RC1 | 8 | 92 | 88 | 4/8 |
| RC2 | 8 | 26 | 17 | 0/8 |
| All | 56 | 405 | 376 | 29/56 |

### Distance with the best-known number of trucks

Root finished: column generation and the cut rounds ended inside the time limit. Root gaps are (best plan - root bound) / best plan over those instances, before and after the subset-row cuts. Gap left: between the best plan known (ours or SINTEF's) and the final bound, over instances with a bound. ALNS gap: mean over the 30-second runs that use the best-known fleet, to the bound.

| Class | Instances | Root finished | Proven optimal | Root gap, no cuts | Root gap, cuts | Gap left | ALNS 30 s gap | Best-known gap |
|---|---|---|---|---|---|---|---|---|
| C1 | 9 | 9 | 9 | 0.00% | 0.00% | -0.00% | 0.00% | 0.00% |
| C2 | 8 | 4 | 4 | 0.00% | 0.00% | 2.38% | 2.63% | 2.63% |
| R1 | 12 | 8 | 4 | 1.38% | 0.60% | 0.70% | 1.15% | 0.72% |
| R2 | 11 | 0 | 0 | n/a | n/a | 12.78% | 15.81% | 15.23% |
| RC1 | 8 | 3 | 3 | 6.34% | 0.01% | 1.08% | 1.76% | 1.12% |
| RC2 | 8 | 0 | 0 | n/a | n/a | 8.35% | 10.26% | 9.25% |
| All | 56 | 24 | 20 | 1.25% | 0.20% | 2.13% | 2.82% | 2.38% |

### The ALNS against proven optima

Instances where the branch-and-price proved the optimal distance at the best-known fleet. ALNS: the 30-second runs with that fleet (5 seeds per instance).

| Class | Proven optimal | ALNS runs at the fleet | Runs at the optimum (within 0.01) | Mean ALNS gap | Worst ALNS gap |
|---|---|---|---|---|---|
| C1 | 9 | 45 | 45 | 0.00% | 0.00% |
| C2 | 4 | 20 | 20 | 0.00% | 0.00% |
| R1 | 4 | 20 | 16 | 0.05% | 0.27% |
| RC1 | 3 | 8 | 6 | 0.01% | 0.03% |
| All | 20 | 93 | 87 | 0.01% | 0.27% |

### Per instance (distance bound)

| Instance | Trucks | Root bound | Lower bound | Best plan | SINTEF | Status | Seconds |
|---|---|---|---|---|---|---|---|
| C101 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 0 |
| C102 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 1 |
| C103 | 10 | 828.06 | 828.06 | 828.06 | 828.06 | optimal | 2 |
| C104 | 10 | 824.78 | 824.78 | 824.78 | 824.78 | optimal | 18 |
| C105 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 0 |
| C106 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 1 |
| C107 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 1 |
| C108 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 1 |
| C109 | 10 | 828.94 | 828.94 | 828.94 | 828.94 | optimal | 2 |
| C201 | 3 | 591.56 | 591.56 | 591.56 | 591.56 | optimal | 19 |
| C202 | 3 | - | 588.05 | 591.56 | 591.56 | root time limit | 120 |
| C203 | 3 | - | 521.69 | 591.17 | 591.17 | root time limit | 120 |
| C204 | 3 | - | none | 590.60 | 590.60 | root time limit | 120 |
| C205 | 3 | 588.88 | 588.88 | 588.88 | 588.88 | optimal | 81 |
| C206 | 3 | 588.49 | 588.49 | 588.49 | 588.49 | optimal | 116 |
| C207 | 3 | 588.29 | 588.29 | 588.29 | 588.29 | optimal | 63 |
| C208 | 3 | - | 563.01 | 588.32 | 588.32 | root time limit | 120 |
| R101 | 19 | 1650.80 | 1650.80 | 1650.80 | 1650.80 | optimal | 1 |
| R102 | 17 | 1486.12 | 1486.12 | 1486.12 | 1486.12 | optimal | 0 |
| R103 | 13 | 1292.65 | 1292.68 | 1292.68 | 1292.68 | optimal | 21 |
| R104 | 9 | - | none | - | 1007.31 | root time limit | 120 |
| R105 | 14 | 1375.29 | 1377.11 | 1377.11 | 1377.11 | optimal | 12 |
| R106 | 12 | 1249.68 | 1251.95 | 1253.10 | 1252.03 | time limit | 120 |
| R107 | 10 | 1097.35 | 1097.35 | 1117.55 | 1104.66 | time limit | 120 |
| R108 | 9 | - | 934.90 | 984.66 | 960.88 | root time limit | 120 |
| R109 | 11 | 1178.13 | 1179.00 | 1199.79 | 1194.73 | time limit | 120 |
| R110 | 10 | - | 1098.01 | - | 1118.84 | root time limit | 120 |
| R111 | 10 | 1091.61 | 1091.61 | 1100.29 | 1096.73 | time limit | 120 |
| R112 | 9 | - | none | - | 982.14 | root time limit | 120 |
| R201 | 4 | - | 1014.74 | 1261.58 | 1252.37 | root time limit | 120 |
| R202 | 3 | - | none | 1199.17 | 1191.70 | root time limit | 120 |
| R203 | 3 | - | none | 962.69 | 939.50 | root time limit | 120 |
| R204 | 2 | - | none | 845.29 | 825.52 | root time limit | 120 |
| R205 | 3 | - | 929.00 | 1065.05 | 994.43 | root time limit | 120 |
| R206 | 3 | - | none | 960.72 | 906.14 | root time limit | 120 |
| R207 | 2 | - | none | 909.20 | 890.61 | root time limit | 120 |
| R208 | 2 | - | none | 735.20 | 726.82 | root time limit | 120 |
| R209 | 3 | - | none | 930.93 | 909.16 | root time limit | 120 |
| R210 | 3 | - | none | 983.44 | 939.37 | root time limit | 120 |
| R211 | 2 | - | none | - | 885.71 | root time limit | 120 |
| RC101 | 14 | 1696.34 | 1696.95 | 1696.95 | 1696.95 | optimal | 6 |
| RC102 | 12 | 1554.75 | 1554.75 | 1554.75 | 1554.75 | optimal | 51 |
| RC103 | 11 | - | 1254.84 | 1264.59 | 1261.67 | root time limit | 120 |
| RC104 | 10 | - | 1109.49 | 1160.60 | 1135.48 | root time limit | 120 |
| RC105 | 13 | 1629.44 | 1629.44 | 1629.44 | 1629.44 | optimal | 8 |
| RC106 | 11 | 1422.07 | 1422.07 | - | 1424.73 | time limit | 120 |
| RC107 | 11 | - | 1216.82 | 1240.57 | 1230.48 | root time limit | 120 |
| RC108 | 10 | - | 1088.33 | 1155.14 | 1139.82 | root time limit | 120 |
| RC201 | 4 | - | 1346.75 | 1446.65 | 1406.94 | root time limit | 120 |
| RC202 | 3 | - | none | 1425.00 | 1365.65 | root time limit | 120 |
| RC203 | 3 | - | none | 1066.37 | 1049.62 | root time limit | 120 |
| RC204 | 3 | - | none | 855.82 | 798.46 | root time limit | 120 |
| RC205 | 4 | - | 1189.98 | 1329.33 | 1297.65 | root time limit | 120 |
| RC206 | 3 | - | 1003.50 | 1153.61 | 1146.32 | root time limit | 120 |
| RC207 | 3 | - | none | 1124.03 | 1061.14 | root time limit | 120 |
| RC208 | 3 | - | none | 845.21 | 828.14 | root time limit | 120 |
