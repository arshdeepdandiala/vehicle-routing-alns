#include <gtest/gtest.h>

#include <sstream>
#include <stdexcept>

#include "test_helpers.hpp"
#include "vrp/instance.hpp"

namespace vrp {
namespace {

TEST(Instance, ParsesTinyInstance) {
    const Instance inst = test::tiny_instance();
    EXPECT_EQ(inst.name, "TINY");
    EXPECT_EQ(inst.fleet_size, 3);
    EXPECT_EQ(inst.capacity, 10);
    EXPECT_EQ(inst.num_customers(), 4);
    EXPECT_EQ(inst.demand[4], 6);
    EXPECT_DOUBLE_EQ(inst.ready[3], 20.0);
    EXPECT_DOUBLE_EQ(inst.due[0], 100.0);
}

TEST(Instance, EuclideanDistancesAreSymmetric) {
    const Instance inst = test::tiny_instance();
    EXPECT_DOUBLE_EQ(inst.dist(0, 2), 5.0);  // 3-4-5 triangle
    EXPECT_DOUBLE_EQ(inst.dist(1, 2), 4.0);
    EXPECT_DOUBLE_EQ(inst.dist(4, 1), 9.0);
    for (int i = 0; i < inst.num_nodes(); ++i) {
        EXPECT_DOUBLE_EQ(inst.dist(i, i), 0.0);
        for (int j = 0; j < inst.num_nodes(); ++j) EXPECT_DOUBLE_EQ(inst.dist(i, j), inst.dist(j, i));
    }
}

TEST(Instance, TruncationKeepsOneDecimal) {
    std::istringstream in(test::kTinyInstance);
    Instance inst = read_solomon(in);
    inst.x[2] = 1.0;  // c_02 = sqrt(1 + 16) = 4.1231...
    inst.build_distances(DistanceRounding::kNone);
    EXPECT_NEAR(inst.dist(0, 2), 4.1231056, 1e-6);
    inst.build_distances(DistanceRounding::kTruncateOneDecimal);
    EXPECT_DOUBLE_EQ(inst.dist(0, 2), 4.1);
}

TEST(Instance, ParsesSolomonC101) {
    const Instance inst = read_solomon_file(VRP_TEST_DATA_DIR "/c101.txt");
    EXPECT_EQ(inst.name, "C101");
    EXPECT_EQ(inst.num_customers(), 100);
    EXPECT_EQ(inst.fleet_size, 25);
    EXPECT_EQ(inst.capacity, 200);
    EXPECT_DOUBLE_EQ(inst.due[0], 1236.0);
    // Customer 1: 45 68 10 912 967 90
    EXPECT_DOUBLE_EQ(inst.x[1], 45.0);
    EXPECT_DOUBLE_EQ(inst.y[1], 68.0);
    EXPECT_EQ(inst.demand[1], 10);
    EXPECT_DOUBLE_EQ(inst.ready[1], 912.0);
    EXPECT_DOUBLE_EQ(inst.due[1], 967.0);
    EXPECT_DOUBLE_EQ(inst.service[1], 90.0);
}

TEST(Instance, RejectsMalformedInput) {
    std::istringstream empty("");
    EXPECT_THROW((void)read_solomon(empty), std::runtime_error);

    std::istringstream no_vehicles("X\nCUSTOMER\nCUST NO.\n0 0 0 0 0 10 0\n");
    EXPECT_THROW((void)read_solomon(no_vehicles), std::runtime_error);

    std::istringstream skipped_id("X\nNUMBER CAPACITY\n1 10\nCUST NO.\n0 0 0 0 0 10 0\n2 1 1 1 0 10 0\n");
    EXPECT_THROW((void)read_solomon(skipped_id), std::runtime_error);

    std::istringstream bad_window("X\nNUMBER CAPACITY\n1 10\nCUST NO.\n0 0 0 0 0 10 0\n1 1 1 1 9 5 0\n");
    EXPECT_THROW((void)read_solomon(bad_window), std::runtime_error);

    EXPECT_THROW((void)read_solomon_file("does/not/exist.txt"), std::runtime_error);
}

}  // namespace
}  // namespace vrp
