#pragma once

#include <span>
#include <string>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/solution.hpp"

namespace vrp {

/// Tolerance on time-window and depot-return checks, to absorb floating-point noise in published solutions.
inline constexpr double kTimeTolerance = 1e-4;

/// Tolerance when comparing total distances.
inline constexpr double kDistanceTolerance = 1e-6;

/// Weight of one vehicle in the solvers' scalar cost. Larger than any Solomon solution's total distance, so
/// minimising vehicle_cost * vehicles + distance is the same as the hierarchical objective of the benchmark.
inline constexpr double kVehicleCost = 1e4;

/// One route simulated from the depot and back, as in constraints (3)-(5) of docs/plan.md.
struct RouteResult {
    double distance = 0.0;   // sum of c_ij along the route
    int load = 0;            // sum of q_i
    double end_time = 0.0;   // arrival back at the depot
    double wait_time = 0.0;  // total waiting before windows open
    int late_customers = 0;  // customers whose service would start after l_i
    bool capacity_ok = true;
    bool depot_return_ok = true;

    [[nodiscard]] bool feasible() const { return capacity_ok && depot_return_ok && late_customers == 0; }
};

/// The full check of a solution. Infeasible solutions still get vehicles and distance, for diagnostics.
struct Evaluation {
    int vehicles = 0;
    double distance = 0.0;
    bool feasible = true;
    std::vector<std::string> violations;  // human-readable, one per problem found
};

/// Simulates one route. Customer ids must be valid (1..n); evaluate() checks that first.
[[nodiscard]] RouteResult evaluate_route(const Instance& instance, std::span<const int> route);

/// Checks visit-once, fleet size, capacity and time windows, and totals vehicles and distance.
[[nodiscard]] Evaluation evaluate(const Instance& instance, const Solution& solution);

/// Hierarchical objective of the benchmark: fewer vehicles first, then shorter distance.
/// Returns true if a is strictly better than b. Both are assumed feasible.
[[nodiscard]] bool is_better(const Evaluation& a, const Evaluation& b);

}  // namespace vrp
