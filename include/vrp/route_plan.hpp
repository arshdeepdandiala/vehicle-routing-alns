#pragma once

#include <cstddef>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/segment.hpp"
#include "vrp/solution.hpp"

namespace vrp {

/// A solution under construction or search, with cached route summaries.
///
/// For route r with customers c_0..c_{m-1}:
///   prefix(r, k) = depot, c_0, ..., c_{k-1}        (k = 0..m)
///   suffix(r, k) = c_k, ..., c_{m-1}, depot        (k = 0..m)
/// so prefix(r, k) ⊕ suffix(r, k) is the whole route for any k. Moves that cut routes and re-join the pieces
/// are checked in O(1) from these caches; applying a move rebuilds only the touched routes, in O(route length).
class RoutePlan {
public:
    explicit RoutePlan(const Instance& instance);
    RoutePlan(const Instance& instance, const Solution& solution);

    [[nodiscard]] const Instance& instance() const { return *inst_; }
    [[nodiscard]] int num_routes() const { return static_cast<int>(routes_.size()); }
    [[nodiscard]] const Route& route(int r) const { return routes_[idx(r)]; }
    [[nodiscard]] int route_size(int r) const { return static_cast<int>(routes_[idx(r)].size()); }

    /// Route index and position of a routed customer, or -1 if unrouted.
    [[nodiscard]] int route_of(int customer) const { return route_of_[idx(customer)]; }
    [[nodiscard]] int pos_of(int customer) const { return pos_of_[idx(customer)]; }

    [[nodiscard]] const Segment& prefix(int r, int k) const { return prefix_[idx(r)][idx(k)]; }
    [[nodiscard]] const Segment& suffix(int r, int k) const { return suffix_[idx(r)][idx(k)]; }
    [[nodiscard]] Segment whole(int r) const;

    /// Replaces route r and refreshes its caches.
    void set_route(int r, Route route);
    /// Appends a route and returns its index.
    int add_route(Route route);
    /// Removes empty routes. Route indices change.
    void drop_empty_routes();

    [[nodiscard]] int num_vehicles() const;
    [[nodiscard]] double distance() const;
    /// kVehicleCost * vehicles + distance (see evaluator.hpp).
    [[nodiscard]] double cost() const;
    /// True if every route meets capacity and time windows (does not check that all customers are routed).
    [[nodiscard]] bool routes_feasible() const;

    [[nodiscard]] Solution to_solution() const;

private:
    static std::size_t idx(int i) { return static_cast<std::size_t>(i); }
    void refresh(int r);

    const Instance* inst_;
    std::vector<Route> routes_;
    std::vector<std::vector<Segment>> prefix_;
    std::vector<std::vector<Segment>> suffix_;
    std::vector<int> route_of_;
    std::vector<int> pos_of_;
};

/// Cost of one route given its whole segment and number of customers (0 for an empty route).
[[nodiscard]] double route_cost(const Segment& whole, int customers);

}  // namespace vrp
