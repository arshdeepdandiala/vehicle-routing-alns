# v1 plan: vehicle routing with time windows in C++20

Status: delivered in v1.0.0 (Dec 17 2026). Results against the targets in section 5 are in
[`results/README.md`](../results/README.md).

This is breadth repo 1 of 3. The core repos model planning problems in Python and hand them to a MIP solver. This
repo shows the other half of OR engineering: writing the search yourself, in C++, fast enough to matter. The question
it answers is: **how close can a hand-built heuristic get to the best published routes, and to Google OR-Tools, in
the same time budget, and which parts of the algorithm earn that result?**

## 1. Business problem

A regional food distributor delivers from one depot to about 100 stores a day. Each store has a delivery window
(the dock is open 6–9 AM, say) and an unloading time; each truck has a capacity. Today a dispatcher builds the routes
with a simple rule, close to the classic savings method, and adds trucks when windows cannot be met.

**Question:** which stores should each truck visit, and in what order, so every store is served inside its window
with the fewest trucks and then the fewest kilometres? How many trucks and how much distance does a good search save
over the rule the dispatcher uses?

The benchmark is public: Solomon's 56 VRPTW instances (100 customers each, six classes: clustered C1/C2, random R1/R2,
mixed RC1/RC2; type 1 has tight windows and short routes, type 2 wide windows and long routes). Best-known solutions
are published by SINTEF. No employer data is used. The business case in the README converts trucks and kilometres to
dollars with stated, generic cost assumptions.

## 2. Mathematical formulation

Reference model only. The repo solves it with heuristics, not a MIP solver; the formulation defines feasibility and
the objective that the C++ evaluator checks.

### Sets and parameters

| Symbol | Meaning |
| --- | --- |
| $N = \{1,\dots,n\}$, $0$ | customers; depot (also $n+1$ as the return copy) |
| $K$ | vehicles (Solomon: 25, identical) |
| $c_{ij}$, $t_{ij}$ | travel distance and time (Euclidean, unrounded, $t_{ij} = c_{ij}$) |
| $q_i$, $Q$ | demand of customer $i$; vehicle capacity |
| $[e_i, l_i]$, $s_i$ | time window (arrival may be early, then waits); service time |
| $M_{ij}$ | $\max(0,\ l_i + s_i + t_{ij} - e_j)$, the tight big-M for the time link |

### Decision variables

$x_{ijk} \in \{0,1\}$ vehicle $k$ travels $i \to j$; $w_{ik} \ge 0$ start of service at $i$ by vehicle $k$.

### Model

Hierarchical objective: fleet size first, then distance (the convention of the published best-known solutions).

```math
\min\ \ \alpha \sum_{k} \sum_{j \in N} x_{0jk} \;+\; \sum_{k} \sum_{i,j} c_{ij}\, x_{ijk}, \qquad \alpha \gg \textstyle\sum c_{ij}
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

Constraint (4) also removes subtours. The variable names carry into the code: `Instance::demand` is $q$,
`Instance::ready`/`due` are $e$/$l$, `Route::start_times` is $w$.

## 3. Approach and why

### Representation and evaluation

A solution is a set of routes (vectors of customer ids). Each route keeps forward and backward summaries: load,
earliest departure, latest arrival and the waiting time it can absorb (Savelsbergh 1992; Vidal et al. 2013). Any
move that cuts routes into pieces and joins them is then checked for capacity and time windows in **O(1)**, not
O(route length). This is the single most important speed decision, and the benchmark (M2) measures it.

### Construction (the dispatcher baseline)

- **Clarke–Wright savings** with time-window checks on each merge. This is the "current practice" baseline.
- **Solomon I1 insertion** (Solomon 1987), the standard VRPTW construction heuristic, as a second start.

### Local search

Relocate, swap, 2-opt\* (exchange route tails between two routes) and Or-opt (move a chain of 1–3 customers), with
granular neighbourhoods: only moves between customers that are among each other's 20 nearest neighbours (Toth and
Vigo 2003). First-improvement, random order.

### Metaheuristic: ALNS with simulated annealing

Adaptive Large Neighbourhood Search (Ropke and Pisinger 2006):

- **Destroy** 5 to 30 customers (5–30% on 100 customers): random, worst-distance, related (Shaw: close in space and
  time), whole route. Tuned down from 10–40% in M3: larger removals slowed each iteration without better results.
- **Repair:** greedy insertion, regret-2 and regret-3 insertion.
- **Adaptive weights:** each operator's chance grows with how often it finds new best, improving or accepted
  solutions, updated every 100 iterations.
- **Acceptance:** simulated annealing, starting temperature set so a 5% worse solution is accepted half the time,
  cooled to a small value by the time limit.
- **Fleet reduction:** for the first half of the budget, remove the route with fewest customers from the best
  solution and search with one truck fewer until every customer fits again, since trucks dominate the objective.
- Local search is applied to complete candidates within 1% of the best distance, so it also polishes near-misses.

Why ALNS and not a genetic algorithm (HGS, the state of the art): ALNS is simple enough to explain on a whiteboard,
each operator is a few dozen lines that can be tested alone, and the ablation in M4 shows what each one is worth.
HGS-level results are not the goal.

### Baselines and comparison

| Method | Role |
| --- | --- |
| Clarke–Wright savings | Dispatcher rule ("before") |
| Solomon I1 + local search | Construction plus descent, no metaheuristic |
| **ALNS (this repo)** | The algorithm |
| Google OR-Tools routing (guided local search) | Industry solver at the same time limit, run from a Python script |
| SINTEF best-known solutions | The bound to report gaps against |

Every solution from every method is re-checked by the same C++ evaluator, so the comparison is like for like.

## 4. Milestones

| Milestone | Delivers | Done when |
| --- | --- | --- |
| **M1 core** | CMake project (C++20, gcc and clang), Solomon parser, instance download script with checksums, solution evaluator and feasibility checker, CLI `vrp solve`, GoogleTest, CI with sanitizers | Hand-built 5-customer cases pass; a known SINTEF solution for C101 evaluates to its published distance |
| **M2 construction + local search** | Savings, Solomon I1, O(1) route summaries, four local-search operators with granular neighbours; Google Benchmark | Every operator keeps solutions feasible (tested on random moves); O(1) vs naive check measured in moves/second |
| **M3 ALNS** | Destroy and repair operators, adaptive weights, SA acceptance, fleet reduction, fixed-seed reproducibility | Same seed gives the same solution; beats I1 + local search on all six classes |
| **M4 experiments** | All 56 instances × 5 seeds at 30 s; OR-Tools at 30 s; gap to best known by class; operator ablation (one part off at a time, 3 seeds × 5 s on the 20 R1 and RC1 instances, to fit the hour); convergence plot | Results table and 2 charts in `results/`; full run under 1 hour on 4 cores |
| **M5 ship** | README (template order), v1.0.0 release notes, career kit and website card | CI green, release notes |

## 5. Targets

- Fleet: match the best-known vehicle count on most type-1 instances; report the count where it does not.
- Distance: average gap to the best known within 3% on instances where the fleet matches, at 30 s per run.
- Against OR-Tools at the same time limit: fewer or equal vehicles and lower average distance. If OR-Tools wins,
  that is reported, with where it wins.
- Against the savings baseline: trucks and kilometres saved per day, converted to dollars in the README.

## 6. Out of scope (scope guard)

- Multiple depots, pickup and delivery, split deliveries, heterogeneous fleets, stochastic travel times.
- Gehring–Homberger 200–1000 customer instances (a scale test only if M4 finishes early).
- CVRP benchmarks (CVRPLIB) as a separate study. CVRP is VRPTW with open windows, so the code supports it; one table
  on a few CVRPLIB instances is a stretch item.
- Python bindings, a web app, parallel search.

## 7. Repo structure

```
vehicle-routing-alns/
  CMakeLists.txt, CMakePresets.json, README.md, LICENSE
  include/vrp/        instance.hpp, solution.hpp, evaluator.hpp, construct.hpp, local_search.hpp, alns.hpp
  src/                matching .cpp files
  apps/vrp_cli.cpp    vrp solve --instance C101 --method alns --time 30 --seed 1
  tests/              GoogleTest (fetched by CMake)
  bench/              Google Benchmark
  data/               get_solomon.sh, checksums, bks.csv (SINTEF)
  scripts/            run_experiments.py, ortools_baseline.py, plots.py
  results/            tables and figures
  .github/workflows/ci.yml
```

## 8. Open decisions for review

1. **Repo name:** `vehicle-routing-alns` (recommended: problem plus method, like `supplier-allocation-milp`), or
   `vrptw-cpp`.
2. **Objective:** fleet first, then distance (recommended: it is how the best-known solutions are ranked, so gaps are
   honest), or distance only with a fixed fleet.
3. **Scope:** VRPTW on Solomon with CVRP as a stretch item (recommended), or both as full studies.

## References

- Solomon, M. M. (1987). Algorithms for the vehicle routing and scheduling problems with time window constraints.
  *Operations Research* 35(2).
- Savelsbergh, M. W. P. (1992). The vehicle routing problem with time windows: minimizing route duration.
  *ORSA Journal on Computing* 4(2).
- Ropke, S. and Pisinger, D. (2006). An adaptive large neighborhood search heuristic for the pickup and delivery
  problem with time windows. *Transportation Science* 40(4).
- Vidal, T., Crainic, T. G., Gendreau, M. and Prins, C. (2013). A hybrid genetic algorithm with adaptive diversity
  management for a large class of vehicle routing problems with time-windows. *Computers & Operations Research* 40(1).
- Toth, P. and Vigo, D. (2003). The granular tabu search and its application to the vehicle-routing problem.
  *INFORMS Journal on Computing* 15(4).
- Clarke, G. and Wright, J. W. (1964). Scheduling of vehicles from a central depot to a number of delivery points.
  *Operations Research* 12(4).
