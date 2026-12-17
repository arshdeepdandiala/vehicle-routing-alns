// vrp: command-line entry point.
//
//   vrp info <instance>
//   vrp evaluate <instance> <solution> [--truncate]
//   vrp solve <instance> [--method M] [--seed N] [--time S] [--iterations N] [--out file] [--history file] [--csv]
//
// Exit codes: 0 success (feasible), 1 infeasible solution, 2 usage or input error.

#include <chrono>
#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "vrp/alns.hpp"
#include "vrp/construct.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/instance.hpp"
#include "vrp/local_search.hpp"
#include "vrp/route_plan.hpp"
#include "vrp/solution.hpp"

namespace {

constexpr int kExitInfeasible = 1;
constexpr int kExitUsage = 2;

void print_usage() {
    std::cerr << "usage:\n"
                 "  vrp info <instance>\n"
                 "  vrp evaluate <instance> <solution> [--truncate]\n"
                 "  vrp solve <instance> [--method M] [--seed N] [--time S] [--iterations N] [--out file]\n"
                 "            [--history file] [--disable list] [--csv]\n"
                 "\n"
                 "  --truncate  truncate each arc to one decimal (CVRPLIB convention)\n"
                 "  --method    savings | i1 | savings-ls | i1-ls | alns (default alns)\n"
                 "  --seed      random seed (default 1)\n"
                 "  --time      alns time limit in seconds (default 10 unless --iterations is given)\n"
                 "  --iterations alns iteration limit; alone, the run is exactly reproducible\n"
                 "  --history   alns: write each new best (iteration,seconds,vehicles,distance) to this CSV\n"
                 "  --disable   alns: comma-separated parts to switch off, for ablation: random, worst, shaw,\n"
                 "              route, greedy, regret-2, regret-3, fleet (the fleet phase), ls (local search)\n"
                 "  --out       write the routes to this file (CVRPLIB layout)\n"
                 "  --csv       print one line: instance,method,seed,vehicles,distance,seconds,feasible\n";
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

// Switches off the parts named in a comma-separated list. Returns false on an unknown name.
bool apply_disable(std::string_view list, vrp::AlnsOptions& opt) {
    while (!list.empty()) {
        const std::size_t comma = list.find(',');
        const std::string_view part = list.substr(0, comma);
        list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
        bool known = false;
        for (std::size_t i = 0; i < vrp::kDestroyOperators.size(); ++i) {
            if (part == vrp::name(vrp::kDestroyOperators[i])) {
                opt.use_destroy[i] = false;
                known = true;
            }
        }
        for (std::size_t i = 0; i < vrp::kRepairOperators.size(); ++i) {
            if (part == vrp::name(vrp::kRepairOperators[i])) {
                opt.use_repair[i] = false;
                known = true;
            }
        }
        if (part == "fleet") {
            opt.fleet_share = 0.0;
            known = true;
        }
        if (part == "ls") {
            opt.local_search = false;
            known = true;
        }
        if (!known) return false;
    }
    return true;
}

int cmd_solve(std::span<const std::string_view> args) {
    std::string instance_path;
    std::string method = "alns";
    std::string out_path;
    std::string history_path;
    double time_limit = -1.0;
    long long iterations = 0;
    std::string disable;
    unsigned seed = 1;
    bool csv = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        const bool has_value = i + 1 < args.size();
        if (arg == "--method" && has_value) {
            method = args[++i];
        } else if (arg == "--seed" && has_value) {
            seed = static_cast<unsigned>(std::stoul(std::string(args[++i])));
        } else if (arg == "--out" && has_value) {
            out_path = args[++i];
        } else if (arg == "--history" && has_value) {
            history_path = args[++i];
        } else if (arg == "--time" && has_value) {
            time_limit = std::stod(std::string(args[++i]));
        } else if (arg == "--disable" && has_value) {
            disable = args[++i];
        } else if (arg == "--iterations" && has_value) {
            iterations = std::stoll(std::string(args[++i]));
        } else if (arg == "--csv") {
            csv = true;
        } else if (instance_path.empty() && !arg.starts_with("--")) {
            instance_path = arg;
        } else {
            print_usage();
            return kExitUsage;
        }
    }
    const bool known =
        method == "savings" || method == "i1" || method == "savings-ls" || method == "i1-ls" || method == "alns";
    if (instance_path.empty() || !known) {
        print_usage();
        return kExitUsage;
    }

    const vrp::Instance inst = vrp::read_solomon_file(instance_path);
    const auto start = std::chrono::steady_clock::now();
    vrp::Solution sol = method.starts_with("savings") ? vrp::savings(inst) : vrp::solomon_i1_best(inst);
    if (method.ends_with("-ls") || method == "alns") {
        vrp::RoutePlan plan(inst, sol);
        std::mt19937 rng(seed);
        vrp::LocalSearch(inst).run(plan, rng);
        sol = plan.to_solution();
    }
    long long alns_iterations = 0;
    if (method == "alns") {
        vrp::AlnsOptions opt;
        opt.seed = seed;
        opt.max_iterations = iterations;
        opt.time_limit = time_limit >= 0.0 ? time_limit : (iterations > 0 ? 0.0 : 10.0);
        if (!apply_disable(disable, opt)) {
            print_usage();
            return kExitUsage;
        }
        const vrp::AlnsResult res = vrp::alns(inst, sol, opt);
        sol = res.best;
        alns_iterations = res.iterations;
        if (!history_path.empty()) {
            std::ofstream out(history_path);
            out << "iteration,seconds,vehicles,distance\n";
            for (const auto& h : res.history) {
                out << h.iteration << ',' << h.seconds << ',' << h.vehicles << ',' << h.distance << '\n';
            }
        }
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const vrp::Evaluation eval = vrp::evaluate(inst, sol);

    if (!out_path.empty()) {
        std::ofstream out(out_path);
        vrp::write_solution(out, sol, eval.distance);
    }
    if (csv) {
        std::printf("%s,%s,%u,%d,%.2f,%.3f,%d\n", inst.name.c_str(), method.c_str(), seed, eval.vehicles, eval.distance,
                    seconds, eval.feasible ? 1 : 0);
    } else {
        std::printf("instance   %s\n", inst.name.c_str());
        std::printf("method     %s (seed %u)\n", method.c_str(), seed);
        std::printf("vehicles   %d\n", eval.vehicles);
        std::printf("distance   %.2f\n", eval.distance);
        std::printf("time       %.3f s\n", seconds);
        if (method == "alns") std::printf("iterations %lld\n", alns_iterations);
        std::printf("feasible   %s\n", eval.feasible ? "yes" : "no");
        for (const auto& v : eval.violations) std::printf("  - %s\n", v.c_str());
    }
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
        if (command == "solve") return cmd_solve(args);
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return kExitUsage;
    }
    print_usage();
    return kExitUsage;
}
