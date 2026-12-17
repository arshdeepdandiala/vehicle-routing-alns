#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include "test_helpers.hpp"
#include "vrp/construct.hpp"
#include "vrp/evaluator.hpp"

namespace vrp {
namespace {

namespace fs = std::filesystem;

// Every route on its own respects capacity, time windows and the depot's closing time.
void expect_routes_feasible(const Instance& inst, const Solution& sol) {
    for (const Route& route : sol.routes) {
        EXPECT_TRUE(evaluate_route(inst, route).feasible());
    }
}

TEST(Savings, TinyInstance) {
    const Instance inst = test::tiny_instance();
    const Solution sol = savings(inst);
    const Evaluation eval = evaluate(inst, sol);
    EXPECT_TRUE(eval.feasible);
    // The largest saving joins 2 and 3 (5 + 4 - 3 = 6). That route then has load 8, so 1 cannot join it,
    // and 4 fits after nobody in time. Result {1} {2,3} {4}: distance 6 + 12 + 12 = 30.
    EXPECT_EQ(eval.vehicles, 3);
    EXPECT_NEAR(eval.distance, 30.0, 1e-9);
}

TEST(SolomonI1, TinyInstanceEverySetting) {
    const Instance inst = test::tiny_instance();
    for (const I1Params& p : i1_parameter_grid()) {
        const Evaluation eval = evaluate(inst, solomon_i1(inst, p));
        EXPECT_TRUE(eval.feasible);
        // Total demand 18 over capacity 10 needs at least two vehicles, and I1 finds two ({4,3} and {1,2}).
        EXPECT_EQ(eval.vehicles, 2);
    }
    EXPECT_EQ(i1_parameter_grid().size(), 8U);
}

class ConstructFixtures : public ::testing::TestWithParam<std::string> {};

TEST_P(ConstructFixtures, BothHeuristicsGiveFeasibleRoutes) {
    const Instance inst = test::fixture(GetParam());
    const Solution s = savings(inst);
    expect_routes_feasible(inst, s);
    EXPECT_TRUE(evaluate(inst, solomon_i1_best(inst)).feasible);
}

INSTANTIATE_TEST_SUITE_P(Fixtures, ConstructFixtures, ::testing::Values("c101", "r101", "rc201"));

TEST(SolomonI1, C101UsesTheBestKnownFleet) {
    // C101 is clustered and easy: I1 alone reaches the 10 vehicles of the best-known solution.
    const Instance inst = test::fixture("c101");
    EXPECT_EQ(evaluate(inst, solomon_i1_best(inst)).vehicles, 10);
}

// Data test: all 56 instances. Savings ignores the fleet limit, so only its routes are checked.
TEST(Construct, AllSolomonInstances) {
    const fs::path dir = fs::path(VRP_SOLOMON_DIR) / "instances";
    if (!fs::exists(dir)) GTEST_SKIP() << "benchmark data missing: run data/get_solomon.sh";
    int count = 0;
    for (const auto& entry : fs::directory_iterator(dir)) {
        const Instance inst = read_solomon_file(entry.path());
        SCOPED_TRACE(inst.name);
        expect_routes_feasible(inst, savings(inst));
        EXPECT_TRUE(evaluate(inst, solomon_i1_best(inst)).feasible);
        ++count;
    }
    EXPECT_EQ(count, 56);
}

}  // namespace
}  // namespace vrp
