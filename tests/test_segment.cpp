#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "test_helpers.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/route_plan.hpp"
#include "vrp/segment.hpp"

namespace vrp {
namespace {

Segment segment_of(const Instance& inst, const Route& route) {
    Segment s = Segment::node(inst, 0);
    for (const int c : route) s = Segment::join(inst, s, Segment::node(inst, c));
    return Segment::join(inst, s, Segment::node(inst, 0));
}

TEST(Segment, TinyRouteMatchesHandComputation) {
    const Instance inst = test::tiny_instance();
    const Segment s = segment_of(inst, {1, 2, 3});
    EXPECT_DOUBLE_EQ(s.distance, 14.0);
    EXPECT_EQ(s.load, 12);
    EXPECT_DOUBLE_EQ(s.time_warp, 0.0);  // on time everywhere, only over capacity
    EXPECT_FALSE(s.feasible(inst));
}

TEST(Segment, TimeWarpMeasuresLateness) {
    const Instance inst = test::tiny_instance();
    // 1 then 4: done at 1 at t=4, drive 9 to arrive at 13, due 8, so 5 units late.
    const Segment s = segment_of(inst, {1, 4});
    EXPECT_NEAR(s.time_warp, 5.0, 1e-9);
    EXPECT_FALSE(s.feasible(inst));
    EXPECT_TRUE(segment_of(inst, {4}).feasible(inst));
}

// The O(1) segment checks must agree with the plain forward simulation in evaluate_route.
class SegmentVsEvaluator : public ::testing::TestWithParam<std::string> {};

TEST_P(SegmentVsEvaluator, RandomRoutesAgree) {
    const Instance inst = test::fixture(GetParam());
    std::mt19937 rng(7);
    std::vector<int> customers(static_cast<std::size_t>(inst.num_customers()));
    std::iota(customers.begin(), customers.end(), 1);
    int feasible_seen = 0;
    for (int trial = 0; trial < 2000; ++trial) {
        std::shuffle(customers.begin(), customers.end(), rng);
        const auto len = static_cast<std::ptrdiff_t>(1 + trial % 8);
        Route route(customers.begin(), customers.begin() + len);
        if (trial % 2 == 0) {  // sorted by due date: mostly feasible routes
            std::sort(route.begin(), route.end(), [&](int a, int b) {
                return inst.due[static_cast<std::size_t>(a)] < inst.due[static_cast<std::size_t>(b)];
            });
        }
        const Segment s = segment_of(inst, route);
        const RouteResult r = evaluate_route(inst, route);
        ASSERT_NEAR(s.distance, r.distance, 1e-9);
        ASSERT_EQ(s.load, r.load);
        ASSERT_EQ(s.feasible(inst), r.feasible()) << "trial " << trial;
        if (r.feasible()) {
            ++feasible_seen;
            // The segment may leave the depot later to skip waiting, so its duration is never longer.
            ASSERT_LE(s.duration, r.end_time - inst.ready[0] + 1e-6) << "trial " << trial;
        }
    }
    EXPECT_GT(feasible_seen, 100);  // the check is not vacuous
}

INSTANTIATE_TEST_SUITE_P(Fixtures, SegmentVsEvaluator, ::testing::Values("c101", "r101", "rc201"));

TEST(RoutePlan, PrefixJoinSuffixIsWholeRouteAtEverySplit) {
    const Instance inst = test::fixture("c101");
    const Solution sol{{{20, 24, 25, 27, 29, 30, 28, 26, 23, 22, 21}, {67, 65, 63, 62, 74, 72, 61, 64, 68, 66, 69}}};
    const RoutePlan plan(inst, sol);
    for (int r = 0; r < plan.num_routes(); ++r) {
        const Segment whole = segment_of(inst, plan.route(r));
        for (int k = 0; k <= plan.route_size(r); ++k) {
            const Segment joined = Segment::join(inst, plan.prefix(r, k), plan.suffix(r, k));
            EXPECT_NEAR(joined.distance, whole.distance, 1e-9);
            EXPECT_NEAR(joined.duration, whole.duration, 1e-9);
            EXPECT_NEAR(joined.time_warp, whole.time_warp, 1e-9);
            EXPECT_EQ(joined.load, whole.load);
        }
    }
}

TEST(RoutePlan, TracksPositionsAndCost) {
    const Instance inst = test::tiny_instance();
    RoutePlan plan(inst, Solution{{{4}, {1, 2}, {3}}});
    EXPECT_EQ(plan.route_of(2), 1);
    EXPECT_EQ(plan.pos_of(2), 1);
    EXPECT_EQ(plan.num_vehicles(), 3);
    EXPECT_NEAR(plan.distance(), 32.0, 1e-9);
    EXPECT_NEAR(plan.cost(), 3 * kVehicleCost + 32.0, 1e-9);
    EXPECT_TRUE(plan.routes_feasible());

    plan.set_route(1, {1});
    plan.set_route(2, {2, 3});
    EXPECT_EQ(plan.route_of(2), 2);
    EXPECT_EQ(plan.pos_of(3), 1);
    plan.set_route(0, {});
    plan.drop_empty_routes();
    EXPECT_EQ(plan.num_routes(), 2);
    EXPECT_EQ(plan.route_of(1), 0);
    EXPECT_EQ(plan.route_of(3), 1);
}

}  // namespace
}  // namespace vrp
