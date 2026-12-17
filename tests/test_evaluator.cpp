#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "test_helpers.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/solution.hpp"

namespace vrp {
namespace {

bool mentions(const Evaluation& eval, const std::string& text) {
    return std::any_of(eval.violations.begin(), eval.violations.end(),
                       [&](const std::string& v) { return v.find(text) != std::string::npos; });
}

TEST(EvaluateRoute, HandComputedRoute) {
    const Instance inst = test::tiny_instance();
    const Route route{1, 2, 3};
    const RouteResult r = evaluate_route(inst, route);
    EXPECT_DOUBLE_EQ(r.distance, 14.0);
    EXPECT_EQ(r.load, 12);
    EXPECT_DOUBLE_EQ(r.wait_time, 8.0);  // arrives at 3 at t=12, window opens at 20
    EXPECT_DOUBLE_EQ(r.end_time, 25.0);
    EXPECT_EQ(r.late_customers, 0);
    EXPECT_FALSE(r.capacity_ok);
    EXPECT_FALSE(r.feasible());
}

TEST(EvaluateRoute, EmptyRouteCostsNothing) {
    const Instance inst = test::tiny_instance();
    const RouteResult r = evaluate_route(inst, Route{});
    EXPECT_DOUBLE_EQ(r.distance, 0.0);
    EXPECT_TRUE(r.feasible());
}

TEST(EvaluateRoute, DetectsLateCustomer) {
    const Instance inst = test::tiny_instance();
    // 1 then 4: leave 1 at t=4, drive 9, arrive at 4 at t=13 > due 8.
    const RouteResult r = evaluate_route(inst, Route{1, 4});
    EXPECT_EQ(r.late_customers, 1);
    EXPECT_FALSE(r.feasible());
}

TEST(EvaluateRoute, ServiceStartingExactlyAtDueDateIsOnTime) {
    Instance inst = test::tiny_instance();
    inst.due[4] = 6.0;  // c_04 = 6, so service starts exactly at the due date
    const RouteResult r = evaluate_route(inst, Route{4});
    EXPECT_EQ(r.late_customers, 0);
    EXPECT_TRUE(r.feasible());
}

TEST(EvaluateRoute, DetectsLateReturnToDepot) {
    Instance inst = test::tiny_instance();
    inst.due[0] = 20.0;
    const RouteResult r = evaluate_route(inst, Route{2, 3});  // back at t=25
    EXPECT_FALSE(r.depot_return_ok);
}

TEST(Evaluate, FeasibleSolution) {
    const Instance inst = test::tiny_instance();
    Solution sol;
    sol.routes = {{4}, {1, 2}, {3}};
    const Evaluation eval = evaluate(inst, sol);
    EXPECT_TRUE(eval.feasible) << (eval.violations.empty() ? "" : eval.violations.front());
    EXPECT_EQ(eval.vehicles, 3);
    // 12 (0-4-0) + 12 (0-1-2-0) + 8 (0-3-0)
    EXPECT_DOUBLE_EQ(eval.distance, 32.0);
}

TEST(Evaluate, ReportsMissingDuplicateAndInvalidCustomers) {
    const Instance inst = test::tiny_instance();
    Solution sol;
    sol.routes = {{4}, {1, 1}, {9}};
    const Evaluation eval = evaluate(inst, sol);
    EXPECT_FALSE(eval.feasible);
    EXPECT_TRUE(mentions(eval, "customer 1 is visited 2 times"));
    EXPECT_TRUE(mentions(eval, "customer 2 is not visited"));
    EXPECT_TRUE(mentions(eval, "invalid customer id 9"));
    EXPECT_TRUE(mentions(eval, "customer 0") == false);
}

TEST(Evaluate, ReportsCapacityAndFleetViolations) {
    Instance inst = test::tiny_instance();
    inst.fleet_size = 1;
    Solution sol;
    sol.routes = {{1, 2, 3}, {4}};
    const Evaluation eval = evaluate(inst, sol);
    EXPECT_FALSE(eval.feasible);
    EXPECT_TRUE(mentions(eval, "exceeds capacity 10"));
    EXPECT_TRUE(mentions(eval, "fleet has 1"));
}

TEST(Evaluate, HierarchicalObjectivePrefersFewerVehicles) {
    Evaluation two{.vehicles = 2, .distance = 100.0, .feasible = true, .violations = {}};
    Evaluation three{.vehicles = 3, .distance = 50.0, .feasible = true, .violations = {}};
    Evaluation two_shorter{.vehicles = 2, .distance = 90.0, .feasible = true, .violations = {}};
    EXPECT_TRUE(is_better(two, three));
    EXPECT_FALSE(is_better(three, two));
    EXPECT_TRUE(is_better(two_shorter, two));
    EXPECT_FALSE(is_better(two, two));
}

// The best-known C101 solution: 10 vehicles, 828.94 in double precision (SINTEF table).
TEST(Evaluate, SintefC101MatchesPublishedDistance) {
    const Instance inst = read_solomon_file(VRP_TEST_DATA_DIR "/c101.txt");
    const Solution sol = read_solution_file(VRP_TEST_DATA_DIR "/c101.sintef.sol");
    const Evaluation eval = evaluate(inst, sol);
    EXPECT_TRUE(eval.feasible);
    EXPECT_EQ(eval.vehicles, 10);
    EXPECT_NEAR(eval.distance, 828.94, 0.005);
}

// The same routes cost 827.3 under the CVRPLIB convention (each arc truncated to one decimal).
TEST(Evaluate, SintefC101UnderTruncatedDistances) {
    const Instance inst = read_solomon_file(VRP_TEST_DATA_DIR "/c101.txt", DistanceRounding::kTruncateOneDecimal);
    const Solution sol = read_solution_file(VRP_TEST_DATA_DIR "/c101.sintef.sol");
    const Evaluation eval = evaluate(inst, sol);
    EXPECT_TRUE(eval.feasible);
    EXPECT_NEAR(eval.distance, 827.3, 1e-6);
}

}  // namespace
}  // namespace vrp
