#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <random>
#include <vector>

#include "test_helpers.hpp"
#include "vrp/bnp.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/master.hpp"
#include "vrp/pricing.hpp"

namespace vrp {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// The depot and the first m customers of an instance, with the fleet capped at `fleet`.
Instance first_customers(const Instance& full, int m, int fleet) {
    Instance sub;
    sub.name = full.name + "-" + std::to_string(m);
    sub.fleet_size = fleet;
    sub.capacity = full.capacity;
    const auto count = static_cast<std::ptrdiff_t>(m) + 1;
    sub.x.assign(full.x.begin(), full.x.begin() + count);
    sub.y.assign(full.y.begin(), full.y.begin() + count);
    sub.demand.assign(full.demand.begin(), full.demand.begin() + count);
    sub.ready.assign(full.ready.begin(), full.ready.begin() + count);
    sub.due.assign(full.due.begin(), full.due.begin() + count);
    sub.service.assign(full.service.begin(), full.service.begin() + count);
    sub.build_distances(full.rounding());
    return sub;
}

// Every feasible elementary route, by depth-first search.
std::vector<Route> all_routes(const Instance& inst) {
    std::vector<Route> out;
    Route path;
    std::vector<char> used(static_cast<std::size_t>(inst.num_nodes()), 0);
    auto dfs = [&](auto&& self) -> void {
        for (int j = 1; j < inst.num_nodes(); ++j) {
            if (used[static_cast<std::size_t>(j)] != 0) continue;
            path.push_back(j);
            if (evaluate_route(inst, path).feasible()) {
                out.push_back(path);
                used[static_cast<std::size_t>(j)] = 1;
                self(self);
                used[static_cast<std::size_t>(j)] = 0;
            }
            path.pop_back();
        }
    };
    dfs(dfs);
    return out;
}

// Optimal plans by brute force: the shortest route for each customer set, then a set-partitioning DP.
struct BruteForce {
    double distance_with_fleet(int fleet) const { return best_with[static_cast<std::size_t>(fleet)]; }
    int min_vehicles = 0;
    std::vector<double> best_with;  // [k] = least distance with at most k routes
};

BruteForce brute_force(const Instance& inst) {
    const int n = inst.num_customers();
    const std::size_t full = (std::size_t{1} << n) - 1;
    std::vector<double> route_cost(full + 1, kInf);
    for (const Route& r : all_routes(inst)) {
        std::size_t mask = 0;
        for (int c : r) mask |= std::size_t{1} << (c - 1);
        route_cost[mask] = std::min(route_cost[mask], evaluate_route(inst, r).distance);
    }
    const int kmax = inst.fleet_size;
    std::vector<std::vector<double>> g(static_cast<std::size_t>(kmax) + 1, std::vector<double>(full + 1, kInf));
    g[0][0] = 0.0;
    for (int k = 1; k <= kmax; ++k) {
        auto& cur = g[static_cast<std::size_t>(k)];
        const auto& prev = g[static_cast<std::size_t>(k - 1)];
        cur[0] = 0.0;
        for (std::size_t mask = 1; mask <= full; ++mask) {
            const std::size_t low = mask & (~mask + 1);
            double best = prev[mask];  // fewer routes allowed
            for (std::size_t s = mask; s != 0; s = (s - 1) & mask) {
                if ((s & low) == 0 || route_cost[s] == kInf) continue;
                best = std::min(best, prev[mask ^ s] + route_cost[s]);
            }
            cur[mask] = best;
        }
    }
    BruteForce out;
    out.best_with.assign(static_cast<std::size_t>(kmax) + 1, kInf);
    out.min_vehicles = -1;
    for (int k = 0; k <= kmax; ++k) {
        out.best_with[static_cast<std::size_t>(k)] = g[static_cast<std::size_t>(k)][full];
        if (out.min_vehicles < 0 && g[static_cast<std::size_t>(k)][full] < kInf) out.min_vehicles = k;
    }
    return out;
}

double reduced_cost(const Instance& inst, const Route& route, const PricingDuals& duals, const ColumnCost& cost) {
    double rc = cost.per_route + cost.per_distance * evaluate_route(inst, route).distance - duals.fleet;
    for (int c : route) rc -= duals.customer[static_cast<std::size_t>(c)];
    return rc;
}

PricingDuals random_duals(const Instance& inst, std::mt19937& rng, double scale) {
    std::uniform_real_distribution<double> u(0.0, 1.0);
    PricingDuals duals;
    duals.customer.assign(static_cast<std::size_t>(inst.num_nodes()), 0.0);
    for (int i = 1; i < inst.num_nodes(); ++i)
        duals.customer[static_cast<std::size_t>(i)] = scale * u(rng) * inst.dist(0, i);
    duals.fleet = -10.0 * u(rng);
    return duals;
}

TEST(Pricing, ExactElementaryPricingMatchesEnumeration) {
    for (const char* name : {"r101", "c101", "rc201"}) {
        const Instance inst = first_customers(test::fixture(name), 11, 25);
        const std::vector<Route> routes = all_routes(inst);
        ASSERT_FALSE(routes.empty());
        const Pricer pricer(inst, inst.num_customers());  // ng = all customers: elementary routes
        std::mt19937 rng(7);
        for (int trial = 0; trial < 20; ++trial) {
            const PricingDuals duals = random_duals(inst, rng, 3.0);
            const ColumnCost cost{1.0, 0.0};
            double best = kInf;
            for (const Route& r : routes) best = std::min(best, reduced_cost(inst, r, duals, cost));

            PricingOptions options;
            options.max_routes = 1000;
            const PricingResult res = pricer.solve(duals, cost, ArcFilter(inst.num_nodes()), options);
            ASSERT_TRUE(res.complete);
            EXPECT_NEAR(res.min_reduced_cost, best, 1e-6) << name << " trial " << trial;
            for (const PricedRoute& r : res.routes) {
                EXPECT_LT(r.reduced_cost, -options.tolerance);
                EXPECT_TRUE(evaluate_route(inst, r.customers).feasible());
                EXPECT_NEAR(r.reduced_cost, reduced_cost(inst, r.customers, duals, cost), 1e-6);
            }
        }
    }
}

TEST(Pricing, NgRelaxationNeverPricesHigherThanElementary) {
    const Instance inst = first_customers(test::fixture("r101"), 25, 25);
    const Pricer elementary(inst, inst.num_customers());
    const Pricer ng1(inst, 1);
    const Pricer ng8(inst, 8);
    std::mt19937 rng(3);
    for (int trial = 0; trial < 10; ++trial) {
        const PricingDuals duals = random_duals(inst, rng, 2.5);
        const ColumnCost cost{1.0, 0.0};
        const ArcFilter all(inst.num_nodes());
        const double e = elementary.solve(duals, cost, all, {}).min_reduced_cost;
        const double r8 = ng8.solve(duals, cost, all, {}).min_reduced_cost;
        const double r1 = ng1.solve(duals, cost, all, {}).min_reduced_cost;
        EXPECT_LE(r8, e + 1e-9);
        EXPECT_LE(r1, r8 + 1e-9);
    }
}

TEST(Pricing, SubsetRowDualsArePricedExactly) {
    const Instance inst = first_customers(test::fixture("r101"), 11, 25);
    const std::vector<Route> routes = all_routes(inst);
    const Pricer pricer(inst, inst.num_customers());
    std::mt19937 rng(11);
    std::uniform_int_distribution<int> customer(1, inst.num_customers());
    std::uniform_real_distribution<double> u(0.0, 1.0);
    for (int trial = 0; trial < 20; ++trial) {
        PricingDuals duals = random_duals(inst, rng, 3.0);
        for (int k = 0; k < 6; ++k) {
            std::array<int, 3> s{customer(rng), customer(rng), customer(rng)};
            if (s[0] == s[1] || s[1] == s[2] || s[0] == s[2]) continue;
            duals.subset_rows.push_back(SubsetRowDual{s, -20.0 * u(rng)});
        }
        const ColumnCost cost{1.0, 0.0};
        double best = kInf;
        for (const Route& r : routes) {
            double rc = reduced_cost(inst, r, duals, cost);
            for (const auto& cut : duals.subset_rows) {
                rc -= cut.dual * MasterProblem::subset_row_coefficient(cut.customers, r);
            }
            best = std::min(best, rc);
        }
        const PricingResult res = pricer.solve(duals, cost, ArcFilter(inst.num_nodes()), {});
        ASSERT_TRUE(res.complete);
        EXPECT_NEAR(res.min_reduced_cost, best, 1e-6) << "trial " << trial;
    }
}

TEST(Pricing, RespectsForbiddenArcs) {
    const Instance inst = first_customers(test::fixture("r101"), 12, 25);
    const Pricer pricer(inst, 8);
    std::mt19937 rng(5);
    const PricingDuals duals = random_duals(inst, rng, 3.0);
    ArcFilter filter(inst.num_nodes());
    for (int j = 1; j < inst.num_nodes(); j += 2) filter.forbid(0, j);
    filter.forbid(2, 4);
    PricingOptions options;
    options.max_routes = 1000;
    const PricingResult res = pricer.solve(duals, {1.0, 0.0}, filter, options);
    ASSERT_FALSE(res.routes.empty());
    for (const PricedRoute& r : res.routes) EXPECT_FALSE(uses_forbidden_arc(r.customers, filter));
}

TEST(Pricing, NgNeighbourhoodHoldsTheNearestCustomers) {
    const Instance inst = test::fixture("c101");
    const Pricer pricer(inst, 8);
    for (int i = 1; i <= inst.num_customers(); ++i) {
        const auto& ng = pricer.ng_neighbourhood(i);
        ASSERT_EQ(ng.size(), 8U);
        EXPECT_TRUE(std::binary_search(ng.begin(), ng.end(), i));
        double farthest_in = 0.0;
        for (int k : ng) farthest_in = std::max(farthest_in, inst.dist(i, k));
        int closer_outside = 0;
        for (int k = 1; k <= inst.num_customers(); ++k) {
            if (!std::binary_search(ng.begin(), ng.end(), k) && inst.dist(i, k) < farthest_in - 1e-9) ++closer_outside;
        }
        EXPECT_EQ(closer_outside, 0) << "customer " << i;
    }
}

TEST(Master, DualsPriceTheBasisAtZero) {
    const Instance inst = first_customers(test::fixture("r101"), 10, 25);
    MasterProblem master(inst, {1.0, 0.0}, 25);
    for (int i = 1; i <= 10; ++i) master.add_route({i});
    EXPECT_FALSE(master.add_route({3}));  // duplicates are ignored
    master.add_route({2, 1});
    const auto lp = master.solve();
    ASSERT_TRUE(lp.optimal);
    EXPECT_NEAR(lp.artificial, 0.0, 1e-9);
    for (std::size_t r = 0; r < master.routes().size(); ++r) {
        if (lp.lambda[r] < 1e-9) continue;
        double rc = master.route_cost(static_cast<int>(r)) - lp.duals.fleet;
        for (int c : master.routes()[r]) rc -= lp.duals.customer[static_cast<std::size_t>(c)];
        EXPECT_NEAR(rc, 0.0, 1e-6);
    }
}

TEST(BranchAndPrice, SubsetRowSeparationFindsTheViolatedTriple) {
    // Three routes at 1/2 that each visit two of {1, 2, 3}: the left-hand side is 3/2 > 1.
    const std::vector<Route> routes{{1, 2}, {2, 3}, {3, 1}, {4}};
    const std::vector<double> lambda{0.5, 0.5, 0.5, 1.0};
    const auto cuts = separate_subset_rows(routes, lambda, 4, 0.05, 10, {});
    ASSERT_EQ(cuts.size(), 1U);
    EXPECT_EQ(cuts[0], (std::array<int, 3>{1, 2, 3}));
    EXPECT_TRUE(separate_subset_rows(routes, lambda, 4, 0.05, 10, cuts).empty());  // already known
    EXPECT_TRUE(separate_subset_rows(routes, lambda, 4, 0.6, 10, {}).empty());     // not violated enough
}

TEST(BranchAndPrice, RemoveRepeatVisitsKeepsFirstVisit) {
    const Solution plan = remove_repeat_visits({{1, 2, 1}, {2, 3}, {2}}, 3);
    ASSERT_EQ(plan.routes.size(), 2U);
    EXPECT_EQ(plan.routes[0], (Route{1, 2}));
    EXPECT_EQ(plan.routes[1], (Route{3}));
}

class SmallInstances : public ::testing::TestWithParam<const char*> {};

TEST_P(SmallInstances, DistanceBoundMatchesBruteForceOptimum) {
    const Instance inst = first_customers(test::fixture(GetParam()), 12, 25);
    const BruteForce opt = brute_force(inst);
    ASSERT_GT(opt.min_vehicles, 0);
    for (int fleet : {opt.min_vehicles, opt.min_vehicles + 1, 25}) {
        BnpOptions options;
        options.max_vehicles = fleet;
        options.time_limit = 30.0;
        const BnpResult res = branch_and_price(inst, options);
        ASSERT_TRUE(res.optimal) << res.status;
        const double expected = opt.distance_with_fleet(fleet);
        EXPECT_NEAR(res.upper_bound, expected, 1e-6) << "fleet " << fleet;
        EXPECT_NEAR(res.lower_bound, expected, 1e-6) << "fleet " << fleet;
        EXPECT_LE(res.root_bound, expected + 1e-6);
        ASSERT_TRUE(res.best.has_value());
        const Evaluation eval = evaluate(inst, *res.best);
        EXPECT_TRUE(eval.feasible);
        EXPECT_LE(eval.vehicles, fleet);
        EXPECT_NEAR(eval.distance, expected, 1e-6);
    }
}

TEST_P(SmallInstances, SameOptimumWithAndWithoutCuts) {
    const Instance inst = first_customers(test::fixture(GetParam()), 12, 25);
    BnpOptions with_cuts;
    with_cuts.time_limit = 30.0;
    with_cuts.min_violation = 0.01;
    BnpOptions without = with_cuts;
    without.cut_rounds = 0;
    const BnpResult a = branch_and_price(inst, with_cuts);
    const BnpResult b = branch_and_price(inst, without);
    ASSERT_TRUE(a.optimal && b.optimal);
    EXPECT_NEAR(a.lower_bound, b.lower_bound, 1e-6);
    EXPECT_EQ(b.cuts, 0);
    EXPECT_GE(a.root_bound + 1e-6, b.root_bound);  // cuts never weaken the root
}

TEST_P(SmallInstances, FleetBoundMatchesBruteForce) {
    const Instance inst = first_customers(test::fixture(GetParam()), 12, 25);
    const BruteForce opt = brute_force(inst);
    BnpOptions options;
    options.objective = BoundObjective::kVehicles;
    options.time_limit = 30.0;
    const BnpResult res = branch_and_price(inst, options);
    ASSERT_TRUE(res.optimal) << res.status;
    EXPECT_EQ(res.lower_bound, opt.min_vehicles);
    EXPECT_EQ(res.upper_bound, opt.min_vehicles);
}

TEST_P(SmallInstances, InfeasibleFleetIsDetected) {
    const Instance inst = first_customers(test::fixture(GetParam()), 12, 25);
    const BruteForce opt = brute_force(inst);
    if (opt.min_vehicles <= 1) GTEST_SKIP() << "one route serves everyone";
    BnpOptions options;
    options.max_vehicles = opt.min_vehicles - 1;
    options.time_limit = 30.0;
    const BnpResult res = branch_and_price(inst, options);
    EXPECT_EQ(res.status, "infeasible");
    EXPECT_FALSE(res.best.has_value());
}

INSTANTIATE_TEST_SUITE_P(Solomon, SmallInstances, ::testing::Values("r101", "c101", "rc201"));

TEST(BranchAndPrice, ProvesTheBestKnownDistanceOnC101) {
    const Instance inst = test::fixture("c101");
    const Solution sintef = read_solution_file(std::string(VRP_TEST_DATA_DIR) + "/c101.sintef.sol");
    BnpOptions options;
    options.incumbent = sintef;
    options.max_vehicles = 10;
    options.time_limit = 60.0;
    const BnpResult res = branch_and_price(inst, options);
    EXPECT_TRUE(res.optimal) << res.status;
    EXPECT_NEAR(res.lower_bound, 828.94, 0.01);
}

TEST(BranchAndPrice, RootOnlyGivesABoundBelowTheIncumbent) {
    const Instance inst = test::fixture("r101");
    BnpOptions options;
    options.branching = false;
    options.integer_heuristic_time = 0.0;
    options.time_limit = 60.0;
    options.max_vehicles = 19;
    const BnpResult res = branch_and_price(inst, options);
    ASSERT_TRUE(res.root_converged);
    EXPECT_LE(res.lower_bound, 1650.80 + 1e-6);  // SINTEF's 19-truck plan
    EXPECT_GT(res.lower_bound, 1600.0);
}

}  // namespace
}  // namespace vrp
