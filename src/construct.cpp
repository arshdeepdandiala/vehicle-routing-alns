#include "vrp/construct.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <utility>

#include "vrp/evaluator.hpp"
#include "vrp/route_plan.hpp"
#include "vrp/segment.hpp"

namespace vrp {

namespace {

std::size_t idx(int i) {
    return static_cast<std::size_t>(i);
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// Clarke and Wright savings
// ---------------------------------------------------------------------------------------------------------------

Solution savings(const Instance& inst) {
    const int n = inst.num_customers();

    // Every customer starts on its own route. inner[r] summarises the customers of route r, without the depot.
    std::vector<Route> routes(idx(n) + 1);
    std::vector<Segment> inner(idx(n) + 1);
    std::vector<int> route_of(idx(n) + 1);
    for (int i = 1; i <= n; ++i) {
        routes[idx(i)] = {i};
        inner[idx(i)] = Segment::node(inst, i);
        route_of[idx(i)] = i;
    }

    struct Saving {
        double value;
        int i;
        int j;
    };
    std::vector<Saving> list;
    list.reserve(idx(n) * idx(n));
    for (int i = 1; i <= n; ++i) {
        for (int j = 1; j <= n; ++j) {
            if (i != j) list.push_back({inst.dist(0, i) + inst.dist(0, j) - inst.dist(i, j), i, j});
        }
    }
    // Ties broken by ids so the result is deterministic across standard libraries.
    std::sort(list.begin(), list.end(), [](const Saving& a, const Saving& b) {
        if (a.value != b.value) return a.value > b.value;
        if (a.i != b.i) return a.i < b.i;
        return a.j < b.j;
    });

    const Segment depot = Segment::node(inst, 0);
    for (const Saving& s : list) {
        if (s.value <= 0.0) break;
        const int a = route_of[idx(s.i)];
        const int b = route_of[idx(s.j)];
        // Join route a (ending in i) to route b (starting with j).
        if (a == b || routes[idx(a)].back() != s.i || routes[idx(b)].front() != s.j) continue;
        const Segment merged = Segment::join(inst, inner[idx(a)], inner[idx(b)]);
        if (!Segment::join(inst, depot, merged, depot).feasible(inst)) continue;

        auto& ra = routes[idx(a)];
        auto& rb = routes[idx(b)];
        for (int c : rb) route_of[idx(c)] = a;
        ra.insert(ra.end(), rb.begin(), rb.end());
        rb.clear();
        inner[idx(a)] = merged;
    }

    Solution solution;
    for (auto& r : routes) {
        if (!r.empty()) solution.routes.push_back(std::move(r));
    }
    return solution;
}

// ---------------------------------------------------------------------------------------------------------------
// Solomon I1
// ---------------------------------------------------------------------------------------------------------------

namespace {

/// Service start times b_k along a route, leaving the depot at e_0 and waiting when early.
/// Entry 0 is the depot departure, entry m+1 the arrival back at the depot.
std::vector<double> start_times(const Instance& inst, const Route& route) {
    std::vector<double> b(route.size() + 2);
    b[0] = inst.ready[0];
    int prev = 0;
    for (std::size_t k = 0; k < route.size(); ++k) {
        const int c = route[k];
        b[k + 1] = std::max(inst.ready[idx(c)], b[k] + inst.service[idx(prev)] + inst.travel_time(prev, c));
        prev = c;
    }
    b[route.size() + 1] = b[route.size()] + inst.service[idx(prev)] + inst.travel_time(prev, 0);
    return b;
}

int pick_seed(const Instance& inst, const std::vector<bool>& routed, SeedRule rule) {
    int best = -1;
    for (int u = 1; u <= inst.num_customers(); ++u) {
        if (routed[idx(u)]) continue;
        if (best < 0) {
            best = u;
            continue;
        }
        const bool better =
            rule == SeedRule::kFarthest ? inst.dist(0, u) > inst.dist(0, best) : inst.due[idx(u)] < inst.due[idx(best)];
        if (better) best = u;
    }
    return best;
}

}  // namespace

Solution solomon_i1(const Instance& inst, const I1Params& p) {
    const int n = inst.num_customers();
    const double alpha2 = 1.0 - p.alpha1;
    std::vector<bool> routed(idx(n) + 1, false);
    routed[0] = true;
    int remaining = n;

    RoutePlan plan(inst);
    while (remaining > 0) {
        const int seed = pick_seed(inst, routed, p.seed);
        const int r = plan.add_route({seed});
        routed[idx(seed)] = true;
        --remaining;

        while (remaining > 0) {
            const Route& route = plan.route(r);
            const std::vector<double> b = start_times(inst, route);
            const int m = static_cast<int>(route.size());

            int best_u = -1;
            int best_pos = -1;
            double best_c2 = -std::numeric_limits<double>::infinity();
            for (int u = 1; u <= n; ++u) {
                if (routed[idx(u)]) continue;
                const Segment node_u = Segment::node(inst, u);
                double best_c1 = std::numeric_limits<double>::infinity();
                int best_k = -1;
                // Insert u at position k: between i = route[k-1] (depot if k = 0) and j = route[k] (depot if k = m).
                for (int k = 0; k <= m; ++k) {
                    const Segment candidate = Segment::join(inst, plan.prefix(r, k), node_u, plan.suffix(r, k));
                    if (!candidate.feasible(inst)) continue;
                    const int i = k == 0 ? 0 : route[idx(k - 1)];
                    const int j = k == m ? 0 : route[idx(k)];
                    const double c11 = inst.dist(i, u) + inst.dist(u, j) - p.mu * inst.dist(i, j);
                    const double b_u =
                        std::max(inst.ready[idx(u)], b[idx(k)] + inst.service[idx(i)] + inst.travel_time(i, u));
                    const double b_j_new =
                        std::max(inst.ready[idx(j)], b_u + inst.service[idx(u)] + inst.travel_time(u, j));
                    const double c12 = b_j_new - b[idx(k + 1)];
                    const double c1 = p.alpha1 * c11 + alpha2 * c12;
                    if (c1 < best_c1) {
                        best_c1 = c1;
                        best_k = k;
                    }
                }
                if (best_k < 0) continue;
                const double c2 = p.lambda * inst.dist(0, u) - best_c1;
                if (c2 > best_c2) {
                    best_c2 = c2;
                    best_u = u;
                    best_pos = best_k;
                }
            }
            if (best_u < 0) break;  // nothing fits: open a new route

            Route next = route;
            next.insert(next.begin() + best_pos, best_u);
            plan.set_route(r, std::move(next));
            routed[idx(best_u)] = true;
            --remaining;
        }
    }
    return plan.to_solution();
}

std::vector<I1Params> i1_parameter_grid() {
    std::vector<I1Params> grid;
    for (SeedRule seed : {SeedRule::kFarthest, SeedRule::kEarliestDue}) {
        for (double lambda : {1.0, 2.0}) {
            for (double alpha1 : {1.0, 0.0}) grid.push_back({1.0, lambda, alpha1, seed});
        }
    }
    return grid;
}

Solution solomon_i1_best(const Instance& inst) {
    // Prefer feasible runs; among them the hierarchical objective decides. (I1 opens routes freely, so a run
    // can exceed the fleet on an unusual instance; it is then kept only if no run fits.)
    Solution best;
    Evaluation best_eval;
    bool have = false;
    for (const I1Params& p : i1_parameter_grid()) {
        Solution s = solomon_i1(inst, p);
        const Evaluation e = evaluate(inst, s);
        const bool wins = !have || (e.feasible && !best_eval.feasible) ||
                          (e.feasible == best_eval.feasible && is_better(e, best_eval));
        if (wins) {
            best = std::move(s);
            best_eval = e;
            have = true;
        }
    }
    return best;
}

}  // namespace vrp
