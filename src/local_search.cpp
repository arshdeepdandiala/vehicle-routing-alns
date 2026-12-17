#include "vrp/local_search.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <utility>

#include "vrp/segment.hpp"

namespace vrp {

namespace {

constexpr double kImprovement = 1e-7;

std::size_t idx(int i) {
    return static_cast<std::size_t>(i);
}

/// Summary of an explicit sequence depot, route..., depot.
Segment route_segment(const Instance& inst, const Route& route) {
    Segment s = Segment::node(inst, 0);
    for (int c : route) s = Segment::join(inst, s, Segment::node(inst, c));
    return Segment::join(inst, s, Segment::node(inst, 0));
}

bool feasible_or_empty(const Instance& inst, const Segment& s, int customers) {
    return customers == 0 || s.feasible(inst);
}

}  // namespace

std::vector<std::vector<int>> nearest_neighbours(const Instance& inst, int k) {
    const int n = inst.num_customers();
    std::vector<std::vector<int>> result(idx(n) + 1);
    std::vector<int> others;
    for (int u = 1; u <= n; ++u) {
        others.clear();
        for (int v = 1; v <= n; ++v) {
            if (v != u) others.push_back(v);
        }
        const auto take = static_cast<std::ptrdiff_t>(std::min<std::size_t>(idx(k), others.size()));
        std::partial_sort(others.begin(), others.begin() + take, others.end(), [&](int a, int b) {
            const double da = inst.dist(u, a);
            const double db = inst.dist(u, b);
            return da < db || (da == db && a < b);
        });
        result[idx(u)].assign(others.begin(), others.begin() + take);
    }
    return result;
}

LocalSearch::LocalSearch(const Instance& instance, LocalSearchOptions options)
    : inst_(&instance), options_(options), neighbours_(nearest_neighbours(instance, options.granularity)) {}

LocalSearchStats LocalSearch::run(RoutePlan& plan, std::mt19937& rng) const {
    LocalSearchStats stats;
    std::vector<int> order(idx(inst_->num_customers()));
    std::iota(order.begin(), order.end(), 1);

    bool improved = true;
    while (improved) {
        improved = false;
        std::shuffle(order.begin(), order.end(), rng);
        for (int u : order) {
            if (plan.route_of(u) < 0) continue;
            for (int v : neighbours(u)) {
                if (plan.route_of(v) < 0) continue;
                bool applied = false;
                if (options_.relocate) applied = try_chain_move(plan, u, v, 1, stats);
                if (options_.or_opt) {
                    for (int len = 2; !applied && len <= options_.max_chain; ++len) {
                        applied = try_chain_move(plan, u, v, len, stats);
                    }
                }
                if (!applied && options_.swap) applied = try_swap(plan, u, v, stats);
                if (!applied && options_.two_opt_star) applied = try_two_opt_star(plan, u, v, stats);
                if (applied) {
                    improved = true;
                    ++stats.moves_applied;
                }
            }
        }
    }
    plan.drop_empty_routes();
    return stats;
}

// Moves the chain of `length` customers starting at u to just before or just after v.
bool LocalSearch::try_chain_move(RoutePlan& plan, int u, int v, int length, LocalSearchStats& stats) const {
    const Instance& inst = *inst_;
    const int r1 = plan.route_of(u);
    const int p = plan.pos_of(u);
    const int m1 = plan.route_size(r1);
    if (p + length > m1) return false;
    const Route& route1 = plan.route(r1);
    const auto chain_begin = route1.begin() + p;
    const auto chain_end = chain_begin + length;
    if (std::find(chain_begin, chain_end, v) != chain_end) return false;

    Segment chain = Segment::node(inst, u);
    for (int k = 1; k < length; ++k) chain = Segment::join(inst, chain, Segment::node(inst, route1[idx(p + k)]));

    const int r2 = plan.route_of(v);
    const Segment old1 = plan.whole(r1);

    if (r1 != r2) {
        const int m2 = plan.route_size(r2);
        const Segment old2 = plan.whole(r2);
        const Segment new1 = Segment::join(inst, plan.prefix(r1, p), plan.suffix(r1, p + length));
        const double before = route_cost(old1, m1) + route_cost(old2, m2);
        for (int k : {plan.pos_of(v), plan.pos_of(v) + 1}) {  // before v, after v
            ++stats.moves_evaluated;
            const Segment new2 = Segment::join(inst, plan.prefix(r2, k), chain, plan.suffix(r2, k));
            const double delta = route_cost(new1, m1 - length) + route_cost(new2, m2 + length) - before;
            if (delta >= -kImprovement || !new2.feasible(inst) || !feasible_or_empty(inst, new1, m1 - length)) {
                continue;
            }
            Route a(route1.begin(), chain_begin);
            a.insert(a.end(), chain_end, route1.end());
            Route moved(chain_begin, chain_end);
            Route b = plan.route(r2);
            b.insert(b.begin() + k, moved.begin(), moved.end());
            plan.set_route(r1, std::move(a));
            plan.set_route(r2, std::move(b));
            return true;
        }
        return false;
    }

    // Same route: rebuild the sequence and its summary.
    Route rest(route1.begin(), chain_begin);
    rest.insert(rest.end(), chain_end, route1.end());
    const Route moved(chain_begin, chain_end);
    const auto v_at = static_cast<int>(std::find(rest.begin(), rest.end(), v) - rest.begin());
    for (int k : {v_at, v_at + 1}) {
        if (k == p) continue;  // puts the chain back where it was
        ++stats.moves_evaluated;
        Route candidate = rest;
        candidate.insert(candidate.begin() + k, moved.begin(), moved.end());
        const Segment s = route_segment(inst, candidate);
        if (s.distance - old1.distance >= -kImprovement || !s.feasible(inst)) continue;
        plan.set_route(r1, std::move(candidate));
        return true;
    }
    return false;
}

// Exchanges u and v between their routes.
bool LocalSearch::try_swap(RoutePlan& plan, int u, int v, LocalSearchStats& stats) const {
    const Instance& inst = *inst_;
    const int r1 = plan.route_of(u);
    const int r2 = plan.route_of(v);
    if (r1 == r2) return false;
    const int p = plan.pos_of(u);
    const int q = plan.pos_of(v);
    ++stats.moves_evaluated;

    const Segment new1 = Segment::join(inst, plan.prefix(r1, p), Segment::node(inst, v), plan.suffix(r1, p + 1));
    const Segment new2 = Segment::join(inst, plan.prefix(r2, q), Segment::node(inst, u), plan.suffix(r2, q + 1));
    const double delta = new1.distance + new2.distance - plan.whole(r1).distance - plan.whole(r2).distance;
    if (delta >= -kImprovement || !new1.feasible(inst) || !new2.feasible(inst)) return false;

    Route a = plan.route(r1);
    Route b = plan.route(r2);
    a[idx(p)] = v;
    b[idx(q)] = u;
    plan.set_route(r1, std::move(a));
    plan.set_route(r2, std::move(b));
    return true;
}

// Exchanges route tails so that u is followed by v (variant A) or v by u (variant B).
bool LocalSearch::try_two_opt_star(RoutePlan& plan, int u, int v, LocalSearchStats& stats) const {
    const Instance& inst = *inst_;
    const int r1 = plan.route_of(u);
    const int r2 = plan.route_of(v);
    if (r1 == r2) return false;
    const int p = plan.pos_of(u);
    const int q = plan.pos_of(v);
    const int m1 = plan.route_size(r1);
    const int m2 = plan.route_size(r2);
    const double before = route_cost(plan.whole(r1), m1) + route_cost(plan.whole(r2), m2);

    // cut1/cut2: how many customers of each route stay at the front.
    for (const auto& [cut1, cut2] : {std::pair{p + 1, q}, std::pair{p, q + 1}}) {
        ++stats.moves_evaluated;
        const Segment new1 = Segment::join(inst, plan.prefix(r1, cut1), plan.suffix(r2, cut2));
        const Segment new2 = Segment::join(inst, plan.prefix(r2, cut2), plan.suffix(r1, cut1));
        const int n1 = cut1 + (m2 - cut2);
        const int n2 = cut2 + (m1 - cut1);
        const double delta = route_cost(new1, n1) + route_cost(new2, n2) - before;
        if (delta >= -kImprovement || !feasible_or_empty(inst, new1, n1) || !feasible_or_empty(inst, new2, n2)) {
            continue;
        }
        const Route& a = plan.route(r1);
        const Route& b = plan.route(r2);
        Route new_a(a.begin(), a.begin() + cut1);
        new_a.insert(new_a.end(), b.begin() + cut2, b.end());
        Route new_b(b.begin(), b.begin() + cut2);
        new_b.insert(new_b.end(), a.begin() + cut1, a.end());
        plan.set_route(r1, std::move(new_a));
        plan.set_route(r2, std::move(new_b));
        return true;
    }
    return false;
}

}  // namespace vrp
