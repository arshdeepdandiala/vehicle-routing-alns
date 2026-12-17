#include <gtest/gtest.h>

#include <algorithm>
#include <ostream>
#include <random>
#include <string>

#include "test_helpers.hpp"
#include "vrp/construct.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/local_search.hpp"
#include "vrp/route_plan.hpp"

namespace vrp {
namespace {

TEST(NearestNeighbours, SortedByDistanceWithoutSelfOrDepot) {
    const Instance inst = test::fixture("c101");
    const auto nn = nearest_neighbours(inst, 5);
    for (int c = 1; c <= inst.num_customers(); ++c) {
        const auto& list = nn[static_cast<std::size_t>(c)];
        ASSERT_EQ(list.size(), 5U);
        EXPECT_EQ(std::count(list.begin(), list.end(), c), 0);
        EXPECT_EQ(std::count(list.begin(), list.end(), 0), 0);
        for (std::size_t i = 1; i < list.size(); ++i) {
            EXPECT_LE(inst.dist(c, list[i - 1]), inst.dist(c, list[i]));
        }
    }
}

TEST(LocalSearch, TinyEmptiesRoutes) {
    // One route per customer (4 vehicles, over the fleet of 3): relocations must merge some of them.
    const Instance inst = test::tiny_instance();
    RoutePlan plan(inst, Solution{{{1}, {2}, {3}, {4}}});
    std::mt19937 rng(1);
    LocalSearch(inst).run(plan, rng);
    const Evaluation eval = evaluate(inst, plan.to_solution());
    EXPECT_TRUE(eval.feasible);
    EXPECT_LE(eval.vehicles, 3);
}

TEST(LocalSearch, TinyStopsAtALocalOptimum) {
    // Savings gives {1} {2,3} {4}. Two vehicles are possible ({1,2} and {4,3}), but getting there needs
    // two moves at once, so a single-move local search stays put. This is the gap the ALNS (M3) closes.
    const Instance inst = test::tiny_instance();
    RoutePlan plan(inst, savings(inst));
    std::mt19937 rng(1);
    LocalSearch(inst).run(plan, rng);
    EXPECT_EQ(plan.num_vehicles(), 3);
    EXPECT_NEAR(plan.distance(), 30.0, 1e-9);
}

struct Case {
    std::string instance;
    bool from_savings;
};

void PrintTo(const Case& c, std::ostream* os) {
    *os << c.instance << (c.from_savings ? " from savings" : " from I1");
}

class LocalSearchFixtures : public ::testing::TestWithParam<Case> {};

TEST_P(LocalSearchFixtures, StaysFeasibleAndNeverWorsens) {
    const Instance inst = test::fixture(GetParam().instance);
    const Solution start = GetParam().from_savings ? savings(inst) : solomon_i1_best(inst);
    RoutePlan plan(inst, start);
    const double before = plan.cost();
    for (const unsigned seed : {1U, 2U, 3U}) {
        RoutePlan p = plan;
        std::mt19937 rng(seed);
        const LocalSearchStats stats = LocalSearch(inst).run(p, rng);
        const Solution sol = p.to_solution();
        const Evaluation eval = evaluate(inst, sol);
        EXPECT_TRUE(std::all_of(sol.routes.begin(), sol.routes.end(),
                                [&](const Route& r) { return evaluate_route(inst, r).feasible(); }));
        EXPECT_LE(p.cost(), before + 1e-9);
        EXPECT_GT(stats.moves_applied, 0);
        // The distance the plan tracks through its segments matches a full re-evaluation.
        EXPECT_NEAR(p.distance(), eval.distance, 1e-6);
        EXPECT_EQ(p.num_vehicles(), eval.vehicles);
    }
}

INSTANTIATE_TEST_SUITE_P(Fixtures, LocalSearchFixtures,
                         ::testing::Values(Case{"c101", true}, Case{"c101", false}, Case{"r101", true},
                                           Case{"r101", false}, Case{"rc201", true}, Case{"rc201", false}),
                         [](const ::testing::TestParamInfo<Case>& param_info) {
                             return param_info.param.instance + (param_info.param.from_savings ? "_savings" : "_i1");
                         });

TEST(LocalSearch, SameSeedSameResult) {
    const Instance inst = test::fixture("r101");
    RoutePlan a(inst, solomon_i1_best(inst));
    RoutePlan b = a;
    std::mt19937 rng_a(42);
    std::mt19937 rng_b(42);
    LocalSearch(inst).run(a, rng_a);
    LocalSearch(inst).run(b, rng_b);
    EXPECT_EQ(a.to_solution().routes, b.to_solution().routes);
}

TEST(LocalSearch, EachOperatorAloneStillImproves) {
    const Instance inst = test::fixture("r101");
    const RoutePlan start(inst, solomon_i1_best(inst));
    for (int op = 0; op < 4; ++op) {
        LocalSearchOptions o;
        o.relocate = op == 0;
        o.or_opt = op == 1;
        o.swap = op == 2;
        o.two_opt_star = op == 3;
        RoutePlan p = start;
        std::mt19937 rng(1);
        LocalSearch(inst, o).run(p, rng);
        EXPECT_LT(p.cost(), start.cost()) << "operator " << op;
        EXPECT_TRUE(evaluate(inst, p.to_solution()).feasible) << "operator " << op;
    }
}

}  // namespace
}  // namespace vrp
