# Results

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
