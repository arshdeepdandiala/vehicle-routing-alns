// Micro-benchmarks for M2.
//
//   BM_InsertCheck_Segments  feasibility + cost of inserting a customer, O(1) from cached prefix/suffix segments
//   BM_InsertCheck_Naive     the same check by copying the route and simulating it from the depot, O(route length)
//   BM_LocalSearch           one full granular local search from the best I1 start
//
// Run: cmake --preset release && cmake --build --preset release && ./build/release/bench/vrp_bench

#include <benchmark/benchmark.h>

#include <random>
#include <string>
#include <vector>

#include "vrp/construct.hpp"
#include "vrp/evaluator.hpp"
#include "vrp/instance.hpp"
#include "vrp/local_search.hpp"
#include "vrp/route_plan.hpp"
#include "vrp/segment.hpp"

namespace {

const char* const kInstances[] = {"c101", "r101", "rc201"};

vrp::Instance load(std::int64_t which) {
    return vrp::read_solomon_file(std::string(VRP_TEST_DATA_DIR) + "/" + kInstances[which] + ".txt");
}

// A fixed list of (customer, route, position) insertions to check, drawn once per run.
struct Probe {
    int customer;
    int route;
    int pos;
};

std::vector<Probe> make_probes(const vrp::RoutePlan& plan, int count) {
    std::mt19937 rng(1);
    std::uniform_int_distribution<int> pick_customer(1, plan.instance().num_customers());
    std::uniform_int_distribution<int> pick_route(0, plan.num_routes() - 1);
    std::vector<Probe> probes;
    probes.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const int r = pick_route(rng);
        std::uniform_int_distribution<int> pick_pos(0, plan.route_size(r));
        probes.push_back({pick_customer(rng), r, pick_pos(rng)});
    }
    return probes;
}

void BM_InsertCheck_Segments(benchmark::State& state) {
    const vrp::Instance inst = load(state.range(0));
    const vrp::RoutePlan plan(inst, vrp::solomon_i1_best(inst));
    const auto probes = make_probes(plan, 4096);
    std::size_t i = 0;
    for (auto _ : state) {
        const Probe& p = probes[i++ & 4095U];
        const vrp::Segment s = vrp::Segment::join(inst, plan.prefix(p.route, p.pos),
                                                  vrp::Segment::node(inst, p.customer), plan.suffix(p.route, p.pos));
        bool feasible = s.feasible(inst);
        double distance = s.distance;
        benchmark::DoNotOptimize(feasible);
        benchmark::DoNotOptimize(distance);
    }
    state.SetItemsProcessed(state.iterations());
    state.SetLabel(inst.name);
}

void BM_InsertCheck_Naive(benchmark::State& state) {
    const vrp::Instance inst = load(state.range(0));
    const vrp::RoutePlan plan(inst, vrp::solomon_i1_best(inst));
    const auto probes = make_probes(plan, 4096);
    std::size_t i = 0;
    vrp::Route candidate;
    for (auto _ : state) {
        const Probe& p = probes[i++ & 4095U];
        const vrp::Route& route = plan.route(p.route);
        candidate.assign(route.begin(), route.end());
        candidate.insert(candidate.begin() + p.pos, p.customer);
        const vrp::RouteResult r = vrp::evaluate_route(inst, candidate);
        bool feasible = r.feasible();
        double distance = r.distance;
        benchmark::DoNotOptimize(feasible);
        benchmark::DoNotOptimize(distance);
    }
    state.SetItemsProcessed(state.iterations());
    state.SetLabel(inst.name);
}

void BM_LocalSearch(benchmark::State& state) {
    const vrp::Instance inst = load(state.range(0));
    const vrp::RoutePlan start(inst, vrp::solomon_i1_best(inst));
    const vrp::LocalSearch ls(inst);
    long long evaluated = 0;
    for (auto _ : state) {
        vrp::RoutePlan plan = start;
        std::mt19937 rng(1);
        evaluated += ls.run(plan, rng).moves_evaluated;
        double cost = plan.cost();
        benchmark::DoNotOptimize(cost);
    }
    state.counters["moves/s"] = benchmark::Counter(static_cast<double>(evaluated), benchmark::Counter::kIsRate);
    state.SetLabel(inst.name);
}

}  // namespace

BENCHMARK(BM_InsertCheck_Segments)->DenseRange(0, 2);
BENCHMARK(BM_InsertCheck_Naive)->DenseRange(0, 2);
BENCHMARK(BM_LocalSearch)->DenseRange(0, 2)->Unit(benchmark::kMillisecond);
