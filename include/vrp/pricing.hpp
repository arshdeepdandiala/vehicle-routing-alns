#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/solution.hpp"

namespace vrp {

/// The arcs the pricing problem may use. Branching on arc flows forbids arcs; everything else is allowed except
/// loops (i -> i). Node 0 is the depot, as start and as end of every route.
class ArcFilter {
public:
    explicit ArcFilter(int num_nodes);

    [[nodiscard]] bool allowed(int i, int j) const { return allowed_[index(i, j)] != 0; }
    void forbid(int i, int j) { allowed_[index(i, j)] = 0; }
    [[nodiscard]] int num_nodes() const { return num_nodes_; }

private:
    [[nodiscard]] std::size_t index(int i, int j) const {
        return static_cast<std::size_t>(i) * static_cast<std::size_t>(num_nodes_) + static_cast<std::size_t>(j);
    }
    int num_nodes_;
    std::vector<char> allowed_;
};

/// Cost of a column (route) r in the master problem: per_route + per_distance * c(r).
/// Distance objective: {1, 0}. Fleet objective: {0, 1}, so the master LP counts routes.
struct ColumnCost {
    double per_distance = 1.0;
    double per_route = 0.0;
};

/// A subset-row cut on three customers S (Jepsen et al. 2008): sum_r floor(|S cap r| / 2) lambda_r <= 1, i.e. at most
/// one route in the plan visits two of the three. `dual` is its LP dual, sigma_S <= 0.
struct SubsetRowDual {
    std::array<int, 3> customers{};
    double dual = 0.0;
};

/// Dual values of the restricted master LP: pi_i for each customer's cover row (index 0 unused), mu for the fleet
/// row and sigma_S for each subset-row cut. The reduced cost of a route r is
///   cost(r) - sum_i a_ir pi_i - mu - sum_S floor(|S cap r| / 2) sigma_S.
struct PricingDuals {
    std::vector<double> customer;
    double fleet = 0.0;
    std::vector<SubsetRowDual> subset_rows;
};

/// At most this many subset-row cuts with a non-zero dual are priced exactly; weaker ones beyond it are ignored, which
/// only makes the pricing optimistic (a lower reduced cost), so bounds stay valid.
inline constexpr int kMaxPricedCuts = 256;

struct PricingOptions {
    /// Heuristic mode keeps only each node's `heuristic_arcs` cheapest outgoing arcs (by reduced cost), ignores
    /// ng-memory in dominance and stops after `max_labels`. It finds negative routes fast but proves nothing.
    bool heuristic = false;
    int heuristic_arcs = 10;
    long long max_labels = 0;  // 0: no limit (exact mode ignores it)

    int max_routes = 100;  // negative reduced-cost routes returned per call
    double tolerance = 1e-6;
    /// Exact mode gives up here and reports complete = false (time_point::max() means never).
    std::chrono::steady_clock::time_point deadline = std::chrono::steady_clock::time_point::max();
};

struct PricedRoute {
    Route customers;  // may revisit a customer (ng-route), never inside its ng-neighbourhood memory
    double reduced_cost = 0.0;
};

struct PricingResult {
    std::vector<PricedRoute> routes;  // reduced cost < -tolerance, most negative first, at most max_routes
    /// The least reduced cost over all ng-routes. Only a valid bound when `complete` is true.
    double min_reduced_cost = 0.0;
    bool complete = false;  // exact mode that ran to the end without hitting the deadline
    long long labels = 0;   // labels created, a measure of effort
};

/// Pricing problem of the column generation: the elementary shortest path problem with resource constraints
/// (ESPPRC) relaxed to ng-routes (Baldacci, Mingozzi and Roberti 2011), solved by forward labelling.
///
/// Each customer i gets an ng-neighbourhood N_i: itself and its ng_size - 1 nearest customers. A label remembers
/// the customers it may not revisit, and on arriving at j forgets those outside N_j. Short cycles (the ones a
/// cheap route would want) stay forbidden, long ones are allowed. The bound is a little weaker than with
/// elementary routes but the labelling is far cheaper, and with ng_size = n it is the exact ESPPRC.
class Pricer {
public:
    /// Throws std::invalid_argument if the instance has more than 127 customers or ng_size < 1.
    Pricer(const Instance& instance, int ng_size);

    [[nodiscard]] PricingResult solve(const PricingDuals& duals, const ColumnCost& cost, const ArcFilter& filter,
                                      const PricingOptions& options) const;

    /// N_i, sorted, including i itself.
    [[nodiscard]] const std::vector<int>& ng_neighbourhood(int i) const { return ng_[static_cast<std::size_t>(i)]; }

private:
    const Instance& instance_;
    std::vector<std::vector<int>> ng_;
    std::vector<std::array<std::uint64_t, 2>> ng_mask_;  // N_i as a bitset over node ids
    std::vector<std::vector<int>> successors_;           // static arcs that capacity and time windows allow
};

}  // namespace vrp
