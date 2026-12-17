#pragma once

#include <array>
#include <cstddef>
#include <random>
#include <string_view>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/route_plan.hpp"
#include "vrp/solution.hpp"

namespace vrp {

/// Penalty per customer left off every route. Larger than kVehicleCost, so leaving a customer out never pays for
/// itself by saving a truck: a partial solution only wins once every customer is back on a route.
inline constexpr double kUnassignedCost = 2e4;

/// A solution under repair: routes plus the customers not on any route.
struct State {
    RoutePlan plan;
    std::vector<int> unassigned;

    [[nodiscard]] double cost() const { return plan.cost() + kUnassignedCost * static_cast<double>(unassigned.size()); }
    [[nodiscard]] bool complete() const { return unassigned.empty(); }
};

/// Destroy operators (Ropke and Pisinger 2006). Each removes customers from their routes into `unassigned`.
enum class Destroy {
    kRandom,  // customers picked uniformly at random
    kWorst,   // customers whose removal saves the most distance, with randomness
    kShaw,    // customers close in space, time window and demand to each other ("related" removal)
    kRoute,   // one whole route, picked at random
};
inline constexpr std::array kDestroyOperators{Destroy::kRandom, Destroy::kWorst, Destroy::kShaw, Destroy::kRoute};

/// Repair operators. Each inserts unassigned customers at their cheapest feasible position.
enum class Repair {
    kGreedy,   // cheapest insertion first
    kRegret2,  // the customer that loses most if not placed in its best route now, looking at 2 routes
    kRegret3,  // the same, looking at 3 routes
};
inline constexpr std::array kRepairOperators{Repair::kGreedy, Repair::kRegret2, Repair::kRegret3};

[[nodiscard]] std::string_view name(Destroy op);
[[nodiscard]] std::string_view name(Repair op);

/// Removes `count` routed customers (all customers of one route for kRoute) and drops routes left empty.
void destroy(State& state, Destroy op, int count, std::mt19937& rng);

/// Inserts unassigned customers until none fits. A new route is opened only while the plan uses fewer than
/// `max_vehicles` routes. Customers that fit nowhere stay unassigned. Deterministic.
void repair(State& state, Repair op, int max_vehicles);

struct AlnsOptions {
    double time_limit = 0.0;       // seconds; 0 means no time limit
    long long max_iterations = 0;  // 0 means no iteration limit. Set at least one of the two.
    unsigned seed = 1;

    // Fleet phase: repeatedly take the best solution, remove its smallest route and search with one truck fewer.
    // It ends after this share of the budget, or after `fleet_stall` iterations without placing more customers.
    double fleet_share = 0.5;
    long long fleet_stall = 20000;

    // Customers removed per iteration: uniform in [min_removed, min(max_removed, max_removed_share * n)].
    int min_removed = 5;
    int max_removed = 50;
    double max_removed_share = 0.3;

    // Simulated annealing on the share of the budget used: T = T0 * end_temperature_ratio^progress, with T0 set so
    // that a solution `start_worse` longer than the start is accepted with probability `start_accept`.
    double start_worse = 0.05;
    double start_accept = 0.5;
    double end_temperature_ratio = 0.002;

    // Adaptive operator weights: updated every `segment_length` iterations with reaction factor `reaction`.
    int segment_length = 100;
    double reaction = 0.1;
    double score_best = 33.0;      // new best solution
    double score_better = 9.0;     // better than the current solution
    double score_accepted = 13.0;  // worse, but accepted

    // Operators the search may pick (for ablation studies). At least one of each kind must stay on.
    std::array<bool, kDestroyOperators.size()> use_destroy{true, true, true, true};
    std::array<bool, kRepairOperators.size()> use_repair{true, true, true};

    // Run the granular local search on complete candidates within this share of the best distance.
    bool local_search = true;
    double local_search_threshold = 0.01;
};

struct AlnsProgress {
    long long iteration;
    double seconds;
    int vehicles;
    double distance;
};

struct AlnsResult {
    Solution best;
    long long iterations = 0;
    double seconds = 0.0;
    std::vector<AlnsProgress> history;  // the start, then one entry per new best solution
    std::array<double, kDestroyOperators.size()> destroy_weights{};
    std::array<double, kRepairOperators.size()> repair_weights{};
    std::array<long long, kDestroyOperators.size()> destroy_used{};
    std::array<long long, kRepairOperators.size()> repair_used{};
};

/// Adaptive large neighbourhood search from `start`, which must visit every customer feasibly.
/// With an iteration limit and no time limit the result depends only on the inputs and the seed.
[[nodiscard]] AlnsResult alns(const Instance& instance, const Solution& start, const AlnsOptions& options);

}  // namespace vrp
