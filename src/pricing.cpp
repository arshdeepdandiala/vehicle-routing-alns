#include "vrp/pricing.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <limits>
#include <numeric>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>

namespace vrp {

namespace {

using Mask = std::array<std::uint64_t, 2>;
using CutMask = std::array<std::uint64_t, kMaxPricedCuts / 64>;

void set_bit(Mask& mask, int i) {
    mask[static_cast<std::size_t>(i) >> 6] |= std::uint64_t{1} << (static_cast<unsigned>(i) & 63U);
}
bool test_bit(const Mask& mask, int i) {
    return ((mask[static_cast<std::size_t>(i) >> 6] >> (static_cast<unsigned>(i) & 63U)) & 1U) != 0;
}
bool is_subset(const Mask& a, const Mask& b) {
    return (a[0] & ~b[0]) == 0 && (a[1] & ~b[1]) == 0;
}

void flip_bit(CutMask& mask, int s) {
    mask[static_cast<std::size_t>(s) >> 6] ^= std::uint64_t{1} << (static_cast<unsigned>(s) & 63U);
}
bool test_cut(const CutMask& mask, int s) {
    return ((mask[static_cast<std::size_t>(s) >> 6] >> (static_cast<unsigned>(s) & 63U)) & 1U) != 0;
}

std::size_t at(int i) {
    return static_cast<std::size_t>(i);
}

// A partial path from the depot to `node`.
struct Label {
    int node;
    int parent;  // index of the label it extends, -1 for the start
    int load;
    double time;  // start of service at node
    double cost;  // reduced cost so far
    Mask ng;      // customers this path may not visit next (ng-memory)
    CutMask odd;  // subset-row cuts whose triple this path has visited an odd number of times
    bool alive;
};

// a dominates b at the same node: no worse in cost, time and load, and remembers no more customers, so every
// extension of b is also an extension of a and costs no less. A cut where a is half-way (odd) and b is not may
// charge a its penalty -sigma_S later and b nothing, so a must be cheaper by those penalties (Jepsen et al. 2008).
bool dominates(const Label& a, const Label& b, bool use_ng, const std::vector<double>& penalty, double tolerance) {
    if (a.time > b.time || a.load > b.load || a.cost > b.cost + tolerance) return false;
    if (use_ng && !is_subset(a.ng, b.ng)) return false;
    double cost = a.cost;
    for (std::size_t w = 0; w < a.odd.size(); ++w) {
        std::uint64_t only_a = a.odd[w] & ~b.odd[w];
        while (only_a != 0) {
            const int bit = std::countr_zero(only_a);
            cost += penalty[w * 64 + static_cast<std::size_t>(bit)];
            if (cost > b.cost + tolerance) return false;
            only_a &= only_a - 1;
        }
    }
    return true;
}

}  // namespace

ArcFilter::ArcFilter(int num_nodes)
    : num_nodes_(num_nodes), allowed_(static_cast<std::size_t>(num_nodes) * static_cast<std::size_t>(num_nodes), 1) {
    for (int i = 0; i < num_nodes; ++i) forbid(i, i);
}

Pricer::Pricer(const Instance& instance, int ng_size) : instance_(instance) {
    const int nodes = instance.num_nodes();
    if (nodes > 128) throw std::invalid_argument("pricing supports at most 127 customers");
    if (ng_size < 1) throw std::invalid_argument("ng_size must be at least 1");

    ng_.resize(at(nodes));
    ng_mask_.assign(at(nodes), Mask{0, 0});
    successors_.resize(at(nodes));
    std::vector<int> customers(at(nodes - 1));
    std::iota(customers.begin(), customers.end(), 1);

    for (int i = 1; i < nodes; ++i) {
        std::vector<int> by_distance = customers;
        std::stable_sort(by_distance.begin(), by_distance.end(), [&](int a, int b) {
            if (a == i || b == i) return a == i && b != i;  // i itself first
            return instance.dist(i, a) < instance.dist(i, b);
        });
        by_distance.resize(std::min(by_distance.size(), at(ng_size)));
        std::sort(by_distance.begin(), by_distance.end());
        for (int k : by_distance) set_bit(ng_mask_[at(i)], k);
        ng_[at(i)] = std::move(by_distance);
    }

    // Static arcs: i -> j is kept only if some route can use it, ignoring duals. Leaving the depot at its opening
    // and serving i as early as possible, j must still be reachable in its window and the depot after j.
    const double depot_due = instance.due[0];
    for (int i = 0; i < nodes; ++i) {
        const double earliest_i = i == 0 ? instance.ready[0] : std::max(instance.ready[at(i)], instance.dist(0, i));
        for (int j = 1; j < nodes; ++j) {
            if (i == j) continue;
            if (instance.demand[at(i)] + instance.demand[at(j)] > instance.capacity) continue;
            const double arrival =
                std::max(instance.ready[at(j)], earliest_i + instance.service[at(i)] + instance.travel_time(i, j));
            if (arrival > instance.due[at(j)]) continue;
            if (arrival + instance.service[at(j)] + instance.travel_time(j, 0) > depot_due) continue;
            successors_[at(i)].push_back(j);
        }
    }
}

PricingResult Pricer::solve(const PricingDuals& duals, const ColumnCost& cost, const ArcFilter& filter,
                            const PricingOptions& options) const {
    const Instance& inst = instance_;
    const int nodes = inst.num_nodes();
    const bool use_ng = !options.heuristic;
    PricingResult result;

    auto arc_cost = [&](int i, int j) { return cost.per_distance * inst.dist(i, j) - duals.customer[at(j)]; };

    // Cuts with a non-zero dual, strongest first, and the cuts each customer belongs to. penalty[s] = -sigma_s >= 0
    // is paid on every second visit to the triple.
    std::vector<int> active;
    for (std::size_t k = 0; k < duals.subset_rows.size(); ++k) {
        if (duals.subset_rows[k].dual < -1e-9) active.push_back(static_cast<int>(k));
    }
    std::sort(active.begin(), active.end(),
              [&](int a, int b) { return duals.subset_rows[at(a)].dual < duals.subset_rows[at(b)].dual; });
    if (active.size() > static_cast<std::size_t>(kMaxPricedCuts)) active.resize(at(kMaxPricedCuts));
    std::vector<double> penalty(at(kMaxPricedCuts), 0.0);
    std::vector<std::vector<int>> cuts_of(at(nodes));
    for (std::size_t s = 0; s < active.size(); ++s) {
        const SubsetRowDual& cut = duals.subset_rows[at(active[s])];
        penalty[s] = -cut.dual;
        for (int c : cut.customers) cuts_of[at(c)].push_back(static_cast<int>(s));
    }

    // Successor lists for this call: the static arcs the filter allows, and in heuristic mode only the cheapest few.
    std::vector<std::vector<int>> succ(at(nodes));
    for (int i = 0; i < nodes; ++i) {
        for (int j : successors_[at(i)]) {
            if (filter.allowed(i, j)) succ[at(i)].push_back(j);
        }
        if (options.heuristic && static_cast<int>(succ[at(i)].size()) > options.heuristic_arcs) {
            auto& list = succ[at(i)];
            std::partial_sort(list.begin(), list.begin() + options.heuristic_arcs, list.end(),
                              [&](int a, int b) { return arc_cost(i, a) < arc_cost(i, b); });
            list.resize(at(options.heuristic_arcs));
        }
    }

    std::vector<Label> labels;
    labels.reserve(1 << 16);
    std::vector<std::vector<int>> bucket(at(nodes));  // alive labels per node
    using Entry = std::pair<double, int>;             // (time, label index), processed in increasing time
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> queue;

    labels.push_back(Label{0, -1, 0, inst.ready[0], cost.per_route - duals.fleet, Mask{0, 0}, CutMask{}, true});
    queue.emplace(inst.ready[0], 0);

    std::vector<std::pair<double, int>> finished;  // (reduced cost of the full route, last label)
    double best = std::numeric_limits<double>::infinity();
    long long pops = 0;
    bool stopped = false;

    while (!queue.empty()) {
        const int index = queue.top().second;
        queue.pop();
        if (!labels[at(index)].alive) continue;
        if (options.heuristic && options.max_labels > 0 && static_cast<long long>(labels.size()) > options.max_labels) {
            stopped = true;
            break;
        }
        if (!options.heuristic && (++pops & 255) == 0 && std::chrono::steady_clock::now() > options.deadline) {
            stopped = true;
            break;
        }
        const Label label = labels[at(index)];  // copy: labels may reallocate below
        const int i = label.node;

        if (i != 0 && filter.allowed(i, 0)) {
            const double total = label.cost + cost.per_distance * inst.dist(i, 0);
            best = std::min(best, total);
            if (total < -options.tolerance) finished.emplace_back(total, index);
        }

        const double leave = label.time + inst.service[at(i)];
        for (int j : succ[at(i)]) {
            if (test_bit(label.ng, j)) continue;
            const int load = label.load + inst.demand[at(j)];
            if (load > inst.capacity) continue;
            const double arrival = std::max(inst.ready[at(j)], leave + inst.travel_time(i, j));
            if (arrival > inst.due[at(j)]) continue;
            if (arrival + inst.service[at(j)] + inst.travel_time(j, 0) > inst.due[0]) continue;

            Label next{j, index, load, arrival, label.cost + arc_cost(i, j), label.ng, label.odd, true};
            for (int cut : cuts_of[at(j)]) {
                if (test_cut(next.odd, cut)) next.cost += penalty[at(cut)];
                flip_bit(next.odd, cut);
            }
            const Mask& keep = ng_mask_[at(j)];
            next.ng[0] &= keep[0];
            next.ng[1] &= keep[1];
            set_bit(next.ng, j);

            auto& list = bucket[at(j)];
            bool dominated = false;
            for (int other : list) {
                if (dominates(labels[at(other)], next, use_ng, penalty, options.tolerance)) {
                    dominated = true;
                    break;
                }
            }
            if (dominated) continue;
            std::erase_if(list, [&](int other) {
                if (dominates(next, labels[at(other)], use_ng, penalty, options.tolerance)) {
                    labels[at(other)].alive = false;
                    return true;
                }
                return false;
            });
            const int id = static_cast<int>(labels.size());
            labels.push_back(next);
            list.push_back(id);
            queue.emplace(arrival, id);
        }
    }

    result.labels = static_cast<long long>(labels.size());
    result.complete = !options.heuristic && !stopped;
    result.min_reduced_cost = best;

    std::sort(finished.begin(), finished.end());
    std::set<Route> seen;
    for (const auto& [reduced, last] : finished) {
        if (static_cast<int>(result.routes.size()) >= options.max_routes) break;
        Route route;
        for (int k = last; labels[at(k)].node != 0; k = labels[at(k)].parent) route.push_back(labels[at(k)].node);
        std::reverse(route.begin(), route.end());
        if (!seen.insert(route).second) continue;
        result.routes.push_back(PricedRoute{std::move(route), reduced});
    }
    return result;
}

}  // namespace vrp
