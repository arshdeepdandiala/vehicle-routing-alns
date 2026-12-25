# Branch-and-price: how close is the ALNS to optimal?

The ALNS finds good plans but proves nothing: a plan 0.5% above the best published one could still be 3% above
the true optimum. This module computes **lower bounds**, numbers no feasible plan can beat, with column generation
and branch-and-price in C++20 and HiGHS. A plan whose cost meets the lower bound is proven optimal; otherwise the
difference is the most it could still be improved.

Results are in the [README](../README.md#45-how-far-from-optimal-branch-and-price-lower-bounds) and
[`results/README.md`](../results/README.md); this page explains the model and each design choice.

## 1. Two bounds for a two-level objective

The benchmark ranks plans by trucks first and distance second. One bound cannot cover both, so the module computes
two, with the same code and a different column cost:

| Bound | Question | Column cost |
|---|---|---|
| Fleet (`--objective vehicles`) | How many trucks does any feasible plan need at least? | 1 per route |
| Distance (`--objective distance --fleet K`) | How short can a plan with at most K trucks be? | route distance |

The experiments use K = the best-known fleet. If the fleet bound equals K, no plan can use fewer trucks, and the
distance bound at K is then a bound on the full two-level objective. A distance bound alone, without a fleet limit,
answers a different question (the one most exact-method papers solve) and would be far below any K-truck plan.

## 2. Formulation

### From arcs to routes (Dantzig–Wolfe)

The arc formulation of the README has a weak LP relaxation: the big-M time constraints let fractional trucks
"teleport". Writing a plan as a choice among whole feasible routes moves capacity and time windows into the
definition of a route, where they are enforced exactly.

Let $\Omega$ be the set of feasible routes: start and end at the depot, load at most $Q$, every service starting in
its window. For route $r$, $a_{ir}$ is the number of visits to customer $i$, $c_r$ its cost and
$\lambda_r \in \{0,1\}$ whether it is driven.

```math
\begin{aligned}
\min\ & \sum_{r \in \Omega} c_r \lambda_r \\
\text{s.t. } & \sum_{r} a_{ir} \lambda_r \ge 1 && \forall i \in N && (\pi_i \ge 0) \\
& K_{\min} \le \sum_{r} \lambda_r \le K_{\max} && && (\mu) \\
& \sum_{r} \left\lfloor \tfrac{|S \cap r|}{2} \right\rfloor \lambda_r \le 1 && \forall S \in \mathcal{S} && (\sigma_S \le 0) \\
& \lambda_r \in \{0, 1\}
\end{aligned}
```

Covering ($\ge 1$) instead of partitioning ($= 1$) keeps the duals $\pi_i$ non-negative and the LP more stable.
It loses nothing: distances satisfy the triangle inequality and early trucks wait, so dropping a repeated visit never
makes a route longer or later (`remove_repeat_visits`). $\mathcal{S}$ is the set of subset-row cuts (section 5),
empty at the start.

### Column generation

$\Omega$ has billions of routes, so the LP is solved over a small subset $\Omega'$ (the *restricted master*), and a
*pricing problem* searches $\Omega$ for a route with negative reduced cost

```math
\bar c_r = c_r - \sum_i a_{ir}\pi_i - \mu - \sum_{S} \left\lfloor \tfrac{|S \cap r|}{2} \right\rfloor \sigma_S .
```

If one exists it joins $\Omega'$ and the LP is solved again; if none exists, the restricted LP value is the LP bound
over all of $\Omega$. The master starts from one-customer routes and the routes of the ALNS plan; artificial
columns with cost $10^5$ keep every node feasible (a node whose converged LP still uses one is infeasible).

### Lower bounds before convergence

Column generation tails off: the last iterations add many columns and move the LP little. A valid bound is
available at every exact pricing call. With at most $K_{\max}$ routes, each at least $\bar c_{\min}$ below the
current prices,

```math
z_{LB} = z_{RMP} + K_{\max} \cdot \min(0,\ \bar c_{\min})
```

(Lagrangian bound). For the fleet bound, where every column costs 1, Farley's bound
$z_{RMP} / (1 - \bar c_{\min})$ is also valid and often tighter. A node is pruned as soon as its bound reaches the
best plan, without waiting for convergence. For the fleet, a bound of 17.2 trucks already proves 18, so bounds are
rounded up before comparing.

## 3. Pricing: ng-route labelling

The pricing problem is an elementary shortest path problem with resource constraints (ESPPRC): find the
cheapest route under arc costs $c_{ij} - \pi_j$ with capacity and time windows. It is NP-hard and the bottleneck of
any branch-and-price for vehicle routing.

**Labelling.** A label is a partial route from the depot: (node, reduced cost, load, time, memory). Labels are
extended along arcs in order of time, and a label is thrown away when another label at the same node is no worse
in every resource:

- cost, time and load all no larger, and
- its memory is a subset of the other's (it is free to visit at least the same customers next).

**ng-routes instead of elementary routes** (Baldacci, Mingozzi and Roberti 2011). Remembering every visited
customer makes labels almost never comparable. Instead each customer $i$ has a neighbourhood $N_i$ of its 8 nearest
customers; a label remembers a visited customer only while the route stays inside that customer's
neighbourhood. Short cycles, the ones a cheap route would want, stay forbidden; long cycles are allowed. The
bound is a little weaker than with elementary routes, but still valid, because every elementary route is also an
ng-route. With `--ng 100` the code is the exact ESPPRC.

**Heuristic pricing first.** Each column generation iteration first prices on a sparse graph (each node's 10
cheapest outgoing arcs, ng-memory ignored in dominance, at most 30,000 labels). Only when that finds nothing does
the exact labelling run; only exact runs give bounds.

**Static arc filter.** An arc $i \to j$ is dropped up front when no route can use it: capacity, the window of $j$
after serving $i$ as early as possible, and the return to the depot.

## 4. Branching

When the LP solution is fractional the node is split:

1. **Number of trucks.** If $\sum_r \lambda_r$ is fractional, say 11.4, the children require at most 11 and at
   least 12 trucks. One change to the fleet row, nothing in the pricing.
2. **Arc flow.** Otherwise branch on the arc whose flow $x_{ij} = \sum_r b_{ijr}\lambda_r$ is closest to 0.5.
   $x_{ij} = 0$ removes the arc; $x_{ij} = 1$ removes every other arc out of $i$ and into $j$. Both are edits to
   the pricing graph, so the pricing problem keeps its structure.

Branching on a single $\lambda_r$ is the textbook mistake: setting $\lambda_r = 0$ requires the pricing to avoid
one specific route, which breaks the shortest path structure, and the tree becomes very unbalanced.

Nodes are explored best bound first, so the global lower bound (the smallest bound among open nodes) rises as fast
as possible. That is the right order when the goal is a bound and a good plan (the ALNS) is already known.

If the LP solution is integral, its routes (after `remove_repeat_visits`) are a feasible plan and the node is
closed. After the root, the restricted master is also solved once as an integer program by HiGHS (5 s) as a primal
heuristic.

## 5. Subset-row cuts

On tight-window instances the root LP of the set-covering model is typically 1 to 4% below the optimum, and
branching alone closes that slowly. Subset-row cuts on three customers (Jepsen, Petersen, Spoorendonk and Pisinger
2008) state that at most one route of a plan can visit two of the three customers in $S$. Fractional LP solutions
violate them all the time: three routes at $\tfrac12$, each visiting two of the three, give a left-hand side of
$\tfrac32$.

- **Separation** enumerates all triples over the customers of fractional routes, keeps those with left-hand side
  above 1.05, and adds the 30 most violated per round, each customer in at most 5 cuts per round. Rounds stop when
  none is violated, after 200 cuts, or when two rounds in a row move the LP by less than 0.01%.
- **Cuts at the root only.** They stay in the master for the whole tree (they are valid everywhere), but are not
  separated again at deeper nodes. Simpler, and most of the gain comes at the root.
- **Pricing with cuts.** The cuts are not expressible as arc costs (they are *non-robust*), so each label carries
  one bit per cut: whether it has visited an odd number of the cut's customers. On the second visit it pays
  $-\sigma_S$. Dominance has to account for it: label $a$ dominates $b$ only if $a$ is cheaper even after paying
  the penalties of the cuts where $a$ is half-way and $b$ is not.

Why the cuts stay valid with ng-routes and covering: they are valid for every plan that visits each customer
exactly once on elementary routes, and such plans are the feasible set of the real problem. Every one of them
lies in some leaf of the tree, so the smallest leaf bound is still a lower bound.

## 6. Engineering

- **One HiGHS model for the whole tree.** Columns are never deleted. At each node, columns that use a forbidden
  arc get upper bound 0 and the fleet row gets the node's limits; HiGHS re-solves from the previous basis.
- **Time limits are honest.** If the exact pricing runs out of time, the node keeps only the bound proven so far;
  at the root that can be no bound at all, and the output says "root time limit".
- **Tests against brute force.** On 11- and 12-customer cuts of R101, C101 and RC201: the exact pricing equals
  the best reduced cost over an enumeration of every feasible route (with and without cut duals), the ng
  relaxation never prices higher than the elementary one, and the branch-and-price optimum equals a set-
  partitioning dynamic program over all customer subsets, for several fleet limits and both objectives. All under
  AddressSanitizer and UndefinedBehaviorSanitizer. The test presets set `detect_container_overflow=0`: on macOS,
  libc++ annotates vectors in our instrumented code, HiGHS is built without the sanitizer, and its presolve then
  trips a known false positive (AddressSanitizer wiki, "ContainerOverflow").

## 7. Results in brief

On all 56 Solomon instances (60 s for the fleet bound, 120 s for the distance bound, starting from a 10-second ALNS
plan): 20 instances proven optimal at the best-known fleet, the best-known fleet proven minimal on 29, and the
subset-row cuts take the average root gap from 1.25% to 0.20% where the root finishes. On the 20 proven optima, 87 of
93 thirty-second ALNS runs reach the optimum (worst 0.27%). No R2 or RC2 root finishes in time. Tables:
[`results/README.md`](../results/README.md#v11-branch-and-price-lower-bounds).

## 8. Limitations

- **Wide time windows (type 2) are out of reach.** Routes there have 30 to 100 customers, and the forward
  labelling creates millions of non-dominated labels; most type-2 roots do not converge in the time limit.
  State-of-the-art codes (Pecin, Pessoa, Poggi and Uchoa 2017; VRPSolver) handle them with bidirectional labelling,
  completion bounds, limited-memory cuts, route enumeration and arc elimination by reduced cost. None of these is
  implemented here; they are the next steps, in roughly that order of value.
- **Fleet bounds are harder than distance bounds.** With a cost of 1 per route, labels differ only by duals, so
  dominance is weak and the pricing is much slower. Where the root does not converge, the fleet bound falls back
  to total demand / capacity.
- **Distances are unrounded,** the SINTEF convention used throughout the repo. Most exact-method papers truncate to
  one decimal, so their optimal values are not directly comparable; `vrp bound` reads the same instances and could
  take `--truncate` with a small change.
- **Cuts only at the root, no strong branching.** Both would shrink the trees on the instances that time out.

## 9. Questions to prepare for

1. *Why set covering and not set partitioning?* Non-negative duals, a more stable LP, and no loss thanks to the
   triangle inequality.
2. *Why is the LP bound of the route formulation stronger than that of the arc formulation?* Capacity and time
   windows are enforced inside each column, so the LP can only mix feasible routes; the arc model's big-M
   constraints are nearly inactive in the LP.
3. *Why ng-routes?* Elementary labelling is exponential in the memory; ng-memory keeps the cycles that matter
   forbidden at a fraction of the cost, and the bound stays valid.
4. *What makes subset-row cuts "non-robust", and what does that cost?* Their duals cannot be written as arc costs,
   so the pricing needs an extra resource per cut and weaker dominance. That is why the number of cuts is capped.
5. *How do you get a valid bound when column generation has not converged?* The Lagrangian bound
   $z_{RMP} + K \bar c_{\min}$, from any exact pricing call.
6. *Why branch on arcs and not on route variables?* Arc decisions edit the pricing graph; route decisions would
   need the pricing to avoid specific paths.
