#pragma once

#include <random>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/route_plan.hpp"

namespace vrp {

struct LocalSearchOptions {
    int granularity = 20;      // moves only between a customer and its this-many nearest customers
    bool relocate = true;      // move one customer, within its route or to another
    bool or_opt = true;        // move a chain of 2..max_chain consecutive customers
    bool swap = true;          // exchange two customers of different routes
    bool two_opt_star = true;  // exchange the tails of two routes
    int max_chain = 3;
};

struct LocalSearchStats {
    long long moves_evaluated = 0;
    long long moves_applied = 0;
};

/// First-improvement descent over granular neighbourhoods (Toth and Vigo, 2003).
///
/// The cost is kVehicleCost * vehicles + distance, so a move that empties a route is always taken when feasible.
/// Inter-route moves are checked in O(1) with the RoutePlan caches; intra-route moves rebuild one route's
/// summary in O(route length).
class LocalSearch {
public:
    explicit LocalSearch(const Instance& instance, LocalSearchOptions options = {});

    /// Improves plan until no move in the neighbourhood improves the cost. Empty routes are dropped at the end.
    /// Customers are scanned in random order, so the result depends on rng.
    LocalSearchStats run(RoutePlan& plan, std::mt19937& rng) const;

    [[nodiscard]] const std::vector<int>& neighbours(int customer) const {
        return neighbours_[static_cast<std::size_t>(customer)];
    }
    [[nodiscard]] const LocalSearchOptions& options() const { return options_; }

private:
    bool try_chain_move(RoutePlan& plan, int u, int v, int length, LocalSearchStats& stats) const;
    bool try_swap(RoutePlan& plan, int u, int v, LocalSearchStats& stats) const;
    bool try_two_opt_star(RoutePlan& plan, int u, int v, LocalSearchStats& stats) const;

    const Instance* inst_;
    LocalSearchOptions options_;
    std::vector<std::vector<int>> neighbours_;
};

/// The k nearest customers of every customer, by distance (entry 0, the depot, is empty).
[[nodiscard]] std::vector<std::vector<int>> nearest_neighbours(const Instance& instance, int k);

}  // namespace vrp
