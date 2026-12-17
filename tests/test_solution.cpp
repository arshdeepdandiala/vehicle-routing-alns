#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>

#include "vrp/solution.hpp"

namespace vrp {
namespace {

TEST(Solution, ReadsSintefLayout) {
    std::istringstream in("Instance name : c101\nAuthors : x\nSolution\nRoute  1 : 81 78 76\nRoute  2 : 57 55\n");
    const Solution sol = read_solution(in);
    ASSERT_EQ(sol.routes.size(), 2U);
    EXPECT_EQ(sol.routes[0], (Route{81, 78, 76}));
    EXPECT_EQ(sol.routes[1], (Route{57, 55}));
}

TEST(Solution, ReadsCvrplibLayoutWithCrLf) {
    std::istringstream in("Route #1: 5 3 7\r\nRoute #2: 13 17\r\nCost 827.3\r\n");
    const Solution sol = read_solution(in);
    ASSERT_EQ(sol.routes.size(), 2U);
    EXPECT_EQ(sol.routes[0], (Route{5, 3, 7}));
}

TEST(Solution, CountsOnlyNonEmptyRoutesAsVehicles) {
    Solution sol;
    sol.routes = {{1, 2}, {}, {3}};
    EXPECT_EQ(sol.num_vehicles(), 2);
}

TEST(Solution, RejectsMalformedRouteLines) {
    std::istringstream no_colon("Route 1 5 3 7\n");
    EXPECT_THROW((void)read_solution(no_colon), std::runtime_error);
    std::istringstream text_id("Route #1: 5 x 7\n");
    EXPECT_THROW((void)read_solution(text_id), std::runtime_error);
}

TEST(Solution, WriteThenReadRoundTrips) {
    Solution sol;
    sol.routes = {{4, 2}, {}, {1, 3}};
    std::ostringstream out;
    write_solution(out, sol, 12.345);
    EXPECT_NE(out.str().find("Cost 12.35"), std::string::npos);

    std::istringstream in(out.str());
    const Solution back = read_solution(in);
    ASSERT_EQ(back.routes.size(), 2U);  // the empty route is not written
    EXPECT_EQ(back.routes[0], (Route{4, 2}));
    EXPECT_EQ(back.routes[1], (Route{1, 3}));
}

}  // namespace
}  // namespace vrp
