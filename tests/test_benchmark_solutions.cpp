// Checks the evaluator against every SINTEF best-known solution file.
//
// Needs the benchmark data: run data/get_solomon.sh first. Without it these tests are skipped.

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>

#include "vrp/evaluator.hpp"
#include "vrp/instance.hpp"
#include "vrp/solution.hpp"

namespace vrp {
namespace {

namespace fs = std::filesystem;

struct Bks {
    int vehicles = 0;
    double distance = 0.0;
};

std::map<std::string, Bks> read_bks(const fs::path& csv) {
    std::map<std::string, Bks> table;
    std::ifstream in(csv);
    std::string line;
    std::getline(in, line);  // header
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string name;
        std::string vehicles;
        std::string distance;
        std::getline(row, name, ',');
        std::getline(row, vehicles, ',');
        std::getline(row, distance, ',');
        table[name] = {std::stoi(vehicles), std::stod(distance)};
    }
    return table;
}

TEST(BenchmarkSolutions, BestKnownTableCoversAllInstances) {
    EXPECT_EQ(read_bks(VRP_BKS_CSV).size(), 56U);
}

TEST(BenchmarkSolutions, EverySintefSolutionIsFeasibleAndMatchesTheTable) {
    const fs::path dir = VRP_SOLOMON_DIR;
    if (!fs::exists(dir / "sintef")) GTEST_SKIP() << "benchmark data missing: run data/get_solomon.sh";

    const auto bks = read_bks(VRP_BKS_CSV);
    int checked = 0;
    for (const auto& entry : fs::directory_iterator(dir / "sintef")) {
        const std::string name = entry.path().stem().string();
        SCOPED_TRACE(name);
        const Instance inst = read_solomon_file(dir / "instances" / entry.path().filename());
        const Evaluation eval = evaluate(inst, read_solution_file(entry.path()));

        EXPECT_TRUE(eval.feasible) << (eval.violations.empty() ? "" : eval.violations.front());
        ASSERT_TRUE(bks.contains(name));
        EXPECT_EQ(eval.vehicles, bks.at(name).vehicles);
        EXPECT_NEAR(eval.distance, bks.at(name).distance, 0.005);
        ++checked;
    }
    EXPECT_EQ(checked, 49);
}

}  // namespace
}  // namespace vrp
