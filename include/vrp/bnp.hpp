#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/solution.hpp"

namespace vrp {

/// What the branch-and-price minimises.
enum class BoundObjective {
    kDistance,  // total distance with at most max_vehicles routes: bounds the distance of a K-truck plan
    kVehicles,  // number of routes: bounds the fleet any feasible plan needs
};

struct BnpOptions {
    BoundObjective objective = BoundObjective::kDistance;
    int max_vehicles = 0;      // K; 0 means the instance's fleet size
    double time_limit = 60.0;  // seconds for the whole search, root included
    bool branching = true;     // false: root column generation only, then stop
    int ng_size = 8;           // ng-neighbourhood size of the pricing (see Pricer)
    int max_routes_per_pricing = 100;
    // Subset-row cuts at the root (Jepsen, Petersen, Spoorendonk and Pisinger 2008). 0 rounds switches them off.
    int cut_rounds = 30;
    int cuts_per_round = 30;
    int max_cuts = 200;                   // kept below kMaxPricedCuts so the pricing charges every cut
    double min_violation = 0.05;          // separate a cut only if its left-hand side exceeds 1 by this much
    double integer_heuristic_time = 5.0;  // HiGHS on the restricted master after the root, 0 to skip
    std::optional<Solution> incumbent;    // a known feasible plan (for example from the ALNS): seeds columns and UB
    bool verbose = false;                 // one line per node on stderr
};

struct BnpResult {
    // Root node
    bool root_converged =
        false;  // column generation finished with exact pricing (else root_bound is a Lagrangian bound or -inf)
    double root_lp = 0.0;                  // value of the restricted master LP when the root stopped
    double root_bound_without_cuts = 0.0;  // root bound before the first subset-row cut
    int cuts = 0;                          // subset-row cuts added at the root
    double root_bound = 0.0;               // valid lower bound proven at the root
    double root_seconds = 0.0;
    int root_iterations = 0;  // master LP solves

    // Whole search
    double lower_bound = 0.0;      // valid lower bound on the objective (for kVehicles, already rounded up)
    double upper_bound = 0.0;      // best feasible plan found, or the incumbent's value; +inf if none
    std::optional<Solution> best;  // the plan behind upper_bound
    bool optimal = false;          // lower_bound meets upper_bound
    int nodes = 0;                 // branch-and-bound nodes solved
    int open_nodes = 0;            // left unexplored at the time limit
    int columns = 0;               // routes generated
    double seconds = 0.0;
    double pricing_seconds = 0.0;
    std::string status;  // "optimal", "time limit", "root time limit" or "infeasible"
};

/// Branch-and-price for the VRPTW (Desrochers, Desrosiers and Solomon 1992), with ng-route pricing,
/// branching on the number of routes and then on arc flows, and best-bound node selection. See
/// docs/branch-and-price.md for the formulation and the reasoning behind each choice.
[[nodiscard]] BnpResult branch_and_price(const Instance& instance, const BnpOptions& options);

/// Most violated subset-row cuts of an LP solution: triples S of customers with
/// sum_r floor(|S cap r| / 2) lambda_r > 1 + min_violation, most violated first, at most `max_cuts`, each customer in
/// at most 5 of them, none already in `existing`.
[[nodiscard]] std::vector<std::array<int, 3>> separate_subset_rows(const std::vector<Route>& routes,
                                                                   const std::vector<double>& lambda, int num_customers,
                                                                   double min_violation, int max_cuts,
                                                                   const std::vector<std::array<int, 3>>& existing);

/// Turns a set of routes that covers every customer (possibly more than once, possibly with repeated visits) into a
/// plan that visits each customer exactly once, by dropping later visits. Dropping a visit never lengthens a
/// route or delays a later stop, because travel times satisfy the triangle inequality and early trucks wait.
[[nodiscard]] Solution remove_repeat_visits(const std::vector<Route>& routes, int num_customers);

}  // namespace vrp
