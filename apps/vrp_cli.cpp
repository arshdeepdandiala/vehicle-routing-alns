// vrp: command-line entry point.
//
//   vrp info <instance>
//   vrp evaluate <instance> <solution> [--truncate]
//
// Exit codes: 0 success (feasible), 1 infeasible solution, 2 usage or input error.

#include <cstdio>
#include <exception>
#include <iostream>
#include <span>
#include <string>
#include <string_view>

#include "vrp/evaluator.hpp"
#include "vrp/instance.hpp"
#include "vrp/solution.hpp"

namespace {

constexpr int kExitInfeasible = 1;
constexpr int kExitUsage = 2;

void print_usage() {
    std::cerr << "usage:\n"
                 "  vrp info <instance>\n"
                 "  vrp evaluate <instance> <solution> [--truncate]\n"
                 "\n"
                 "  --truncate  truncate each arc to one decimal (CVRPLIB convention)\n";
}

int cmd_info(std::span<const std::string_view> args) {
    if (args.size() != 1) {
        print_usage();
        return kExitUsage;
    }
    const vrp::Instance inst = vrp::read_solomon_file(std::string(args[0]));
    int total_demand = 0;
    for (int q : inst.demand) total_demand += q;
    std::printf("instance        %s\n", inst.name.c_str());
    std::printf("customers       %d\n", inst.num_customers());
    std::printf("fleet size      %d\n", inst.fleet_size);
    std::printf("capacity        %d\n", inst.capacity);
    std::printf("total demand    %d (at least %d vehicles by capacity)\n", total_demand,
                (total_demand + inst.capacity - 1) / inst.capacity);
    std::printf("horizon         [%.0f, %.0f]\n", inst.ready[0], inst.due[0]);
    return 0;
}

int cmd_evaluate(std::span<const std::string_view> args) {
    auto rounding = vrp::DistanceRounding::kNone;
    std::string instance_path;
    std::string solution_path;
    for (std::string_view arg : args) {
        if (arg == "--truncate") {
            rounding = vrp::DistanceRounding::kTruncateOneDecimal;
        } else if (instance_path.empty()) {
            instance_path = arg;
        } else if (solution_path.empty()) {
            solution_path = arg;
        } else {
            print_usage();
            return kExitUsage;
        }
    }
    if (solution_path.empty()) {
        print_usage();
        return kExitUsage;
    }

    const vrp::Instance inst = vrp::read_solomon_file(instance_path, rounding);
    const vrp::Solution sol = vrp::read_solution_file(solution_path);
    const vrp::Evaluation eval = vrp::evaluate(inst, sol);

    std::printf("instance   %s\n", inst.name.c_str());
    std::printf("vehicles   %d\n", eval.vehicles);
    std::printf("distance   %.2f\n", eval.distance);
    std::printf("feasible   %s\n", eval.feasible ? "yes" : "no");
    for (const auto& v : eval.violations) std::printf("  - %s\n", v.c_str());
    return eval.feasible ? 0 : kExitInfeasible;
}

}  // namespace

int main(int argc, char** argv) {
    const std::span<char*> raw(argv, static_cast<std::size_t>(argc));
    if (raw.size() < 2) {
        print_usage();
        return kExitUsage;
    }
    std::vector<std::string_view> args(raw.begin() + 2, raw.end());
    const std::string_view command = raw[1];

    try {
        if (command == "info") return cmd_info(args);
        if (command == "evaluate") return cmd_evaluate(args);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return kExitUsage;
    }
    print_usage();
    return kExitUsage;
}
