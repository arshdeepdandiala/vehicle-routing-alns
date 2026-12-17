#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <random>
#include <set>
#include <stdexcept>
#include <string>

#include "test_helpers.hpp"
#include "vrp/alns.hpp"
#include "vrp/construct.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/local_search.hpp"

namespace vrp {
namespace {

Solution i1_ls(const Instance& inst) {
    RoutePlan plan(inst, solomon_i1_best(inst));
    std::mt19937 rng(1);
    LocalSearch(inst).run(plan, rng);
    return plan.to_solution();
}

// Every customer is either on exactly one route, at the position the plan records, or unassigned.
void expect_consistent(const Instance& inst, const State& s) {
    std::set<int> seen;
    for (int r = 0; r < s.plan.num_routes(); ++r) {
        EXPECT_FALSE(s.plan.route(r).empty());
        for (int k = 0; k < s.plan.route_size(r); ++k) {
            const int c = s.plan.route(r)[static_cast<std::size_t>(k)];
            EXPECT_TRUE(seen.insert(c).second) << "customer " << c << " twice";
            EXPECT_EQ(s.plan.route_of(c), r);
            EXPECT_EQ(s.plan.pos_of(c), k);
        }
    }
    for (const int c : s.unassigned) {
        EXPECT_TRUE(seen.insert(c).second) << "customer " << c << " twice";
        EXPECT_EQ(s.plan.route_of(c), -1);
    }
    EXPECT_EQ(seen.size(), static_cast<std::size_t>(inst.num_customers()));
}

class DestroyOps : public ::testing::TestWithParam<Destroy> {};

TEST_P(DestroyOps, RemovesTheRightCustomersAndKeepsThePlanConsistent) {
    const Instance inst = test::fixture("r101");
    const Solution start = i1_ls(inst);
    std::mt19937 rng(3);
    for (int trial = 0; trial < 20; ++trial) {
        State s{RoutePlan(inst, start), {}};
        destroy(s, GetParam(), 15, rng);
        expect_consistent(inst, s);
        if (GetParam() == Destroy::kRoute) {
            EXPECT_EQ(s.plan.num_vehicles(), static_cast<int>(start.routes.size()) - 1);
        } else {
            EXPECT_EQ(s.unassigned.size(), 15U);
        }
        EXPECT_TRUE(s.plan.routes_feasible());  // removing customers never breaks a time window
    }
}

INSTANTIATE_TEST_SUITE_P(All, DestroyOps, ::testing::ValuesIn(kDestroyOperators),
                         [](const ::testing::TestParamInfo<Destroy>& param_info) {
                             std::string n(name(param_info.param));
                             return n;
                         });

class RepairOps : public ::testing::TestWithParam<Repair> {};

TEST_P(RepairOps, PutsEveryCustomerBackFeasibly) {
    const Instance inst = test::fixture("rc201");
    const Solution start = i1_ls(inst);
    std::mt19937 rng(5);
    for (const Destroy d : kDestroyOperators) {
        State s{RoutePlan(inst, start), {}};
        destroy(s, d, 25, rng);
        repair(s, GetParam(), inst.fleet_size);
        expect_consistent(inst, s);
        EXPECT_TRUE(s.complete());
        EXPECT_TRUE(evaluate(inst, s.plan.to_solution()).feasible);
    }
}

TEST_P(RepairOps, LeavesCustomersOutRatherThanBreakTheTruckLimit) {
    const Instance inst = test::tiny_instance();
    // Route {1,2} has load 8 of 10, so neither 3 (load 4) nor 4 (load 6) fits on it.
    State s{RoutePlan(inst, Solution{{{1, 2}}}), {3, 4}};
    repair(s, GetParam(), 1);
    EXPECT_EQ(s.plan.num_vehicles(), 1);
    EXPECT_EQ(s.unassigned.size(), 2U);
    repair(s, GetParam(), 2);
    EXPECT_EQ(s.plan.num_vehicles(), 2);  // {4,3} fits on one new truck
    EXPECT_TRUE(s.complete());
    expect_consistent(inst, s);
    EXPECT_TRUE(s.plan.routes_feasible());
}

INSTANTIATE_TEST_SUITE_P(All, RepairOps, ::testing::ValuesIn(kRepairOperators),
                         [](const ::testing::TestParamInfo<Repair>& param_info) {
                             std::string n(name(param_info.param));
                             std::replace(n.begin(), n.end(), '-', '_');
                             return n;
                         });

AlnsOptions iterations(long long n, unsigned seed = 1) {
    AlnsOptions o;
    o.max_iterations = n;
    o.seed = seed;
    return o;
}

TEST(Alns, NoBudgetReturnsTheStart) {
    const Instance inst = test::fixture("c101");
    const Solution start = i1_ls(inst);
    const AlnsResult res = alns(inst, start, AlnsOptions{});
    EXPECT_EQ(res.iterations, 0);
    EXPECT_EQ(res.best.routes, start.routes);
}

TEST(Alns, TinyFindsTheTwoTruckSolution) {
    // Savings gives three trucks and local search cannot improve it (see TinyStopsAtALocalOptimum).
    const Instance inst = test::tiny_instance();
    const AlnsResult res = alns(inst, savings(inst), iterations(200));
    const Evaluation eval = evaluate(inst, res.best);
    EXPECT_TRUE(eval.feasible);
    EXPECT_EQ(eval.vehicles, 2);
}

TEST(Alns, R101RemovesTrucksAndStaysFeasible) {
    const Instance inst = test::fixture("r101");
    const Solution start = i1_ls(inst);
    const Evaluation before = evaluate(inst, start);
    const AlnsResult res = alns(inst, start, iterations(1500));
    const Evaluation after = evaluate(inst, res.best);
    EXPECT_TRUE(after.feasible);
    EXPECT_LT(after.vehicles, before.vehicles);
    EXPECT_EQ(res.iterations, 1500);
    EXPECT_EQ(std::accumulate(res.destroy_used.begin(), res.destroy_used.end(), 0LL), 1500);
    EXPECT_EQ(std::accumulate(res.repair_used.begin(), res.repair_used.end(), 0LL), 1500);
}

TEST(Alns, HistoryOnlyEverImproves) {
    const Instance inst = test::fixture("rc201");
    const AlnsResult res = alns(inst, i1_ls(inst), iterations(1000));
    ASSERT_GE(res.history.size(), 2U);
    for (std::size_t i = 1; i < res.history.size(); ++i) {
        const auto& a = res.history[i - 1];
        const auto& b = res.history[i];
        EXPECT_TRUE(b.vehicles < a.vehicles || (b.vehicles == a.vehicles && b.distance < a.distance));
        EXPECT_GT(b.iteration, a.iteration);
    }
    const Evaluation eval = evaluate(inst, res.best);
    EXPECT_EQ(eval.vehicles, res.history.back().vehicles);
    EXPECT_NEAR(eval.distance, res.history.back().distance, 1e-6);
}

TEST(Alns, SameSeedSameResultWithAnIterationBudget) {
    const Instance inst = test::fixture("r101");
    const Solution start = i1_ls(inst);
    const AlnsResult a = alns(inst, start, iterations(500, 7));
    const AlnsResult b = alns(inst, start, iterations(500, 7));
    EXPECT_EQ(a.best.routes, b.best.routes);
    EXPECT_EQ(a.history.size(), b.history.size());
}

TEST(Alns, DisabledOperatorsAreNeverChosen) {
    const Instance inst = test::fixture("r101");
    AlnsOptions opt = iterations(600);
    opt.use_destroy = {true, false, true, false};  // random and Shaw only
    opt.use_repair = {true, false, false};         // greedy only
    const AlnsResult res = alns(inst, i1_ls(inst), opt);
    EXPECT_TRUE(evaluate(inst, res.best).feasible);
    for (std::size_t i = 0; i < kDestroyOperators.size(); ++i) {
        if (opt.use_destroy[i]) {
            EXPECT_GT(res.destroy_used[i], 0) << name(kDestroyOperators[i]);
        } else {
            EXPECT_EQ(res.destroy_used[i], 0) << name(kDestroyOperators[i]);
        }
    }
    EXPECT_EQ(res.repair_used[0], 600);
}

TEST(Alns, NeedsAtLeastOneOperatorOfEachKind) {
    const Instance inst = test::fixture("c101");
    const Solution start = i1_ls(inst);
    AlnsOptions no_destroy = iterations(10);
    no_destroy.use_destroy = {false, false, false, false};
    EXPECT_THROW((void)alns(inst, start, no_destroy), std::invalid_argument);
    AlnsOptions no_repair = iterations(10);
    no_repair.use_repair = {false, false, false};
    EXPECT_THROW((void)alns(inst, start, no_repair), std::invalid_argument);
}

}  // namespace
}  // namespace vrp
