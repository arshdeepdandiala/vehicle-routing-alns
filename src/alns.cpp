#include "vrp/alns.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <utility>

#include "vrp/evaluator.hpp"
#include "vrp/local_search.hpp"
#include "vrp/segment.hpp"

namespace vrp {

namespace {

std::size_t idx(int i) {
    return static_cast<std::size_t>(i);
}

constexpr double kEpsilon = 1e-7;
constexpr double kWorstRandomness = 3.0;  // Ropke and Pisinger's p for worst removal
constexpr double kShawRandomness = 6.0;   // and for Shaw removal

// Picks index floor(y^p * size) for y uniform in [0, 1): small indices (the best candidates) are favoured.
std::size_t biased_index(std::size_t size, double p, std::mt19937& rng) {
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    const auto i = static_cast<std::size_t>(std::pow(unit(rng), p) * static_cast<double>(size));
    return std::min(i, size - 1);
}

std::vector<int> routed_customers(const RoutePlan& plan) {
    std::vector<int> out;
    for (int r = 0; r < plan.num_routes(); ++r) out.insert(out.end(), plan.route(r).begin(), plan.route(r).end());
    std::sort(out.begin(), out.end());
    return out;
}

// Takes `removed` off their routes, drops emptied routes and adds them to the unassigned list.
void remove_customers(State& state, std::vector<int> removed) {  // by value: callers may pass a route of the plan
    RoutePlan& plan = state.plan;
    std::vector<char> gone(idx(plan.instance().num_nodes()), 0);
    std::vector<int> touched;
    for (const int c : removed) {
        gone[idx(c)] = 1;
        touched.push_back(plan.route_of(c));
    }
    std::sort(touched.begin(), touched.end());
    touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
    for (const int r : touched) {
        Route kept;
        for (const int c : plan.route(r)) {
            if (gone[idx(c)] == 0) kept.push_back(c);
        }
        plan.set_route(r, std::move(kept));
    }
    plan.drop_empty_routes();
    state.unassigned.insert(state.unassigned.end(), removed.begin(), removed.end());
}

double removal_saving(const RoutePlan& plan, int c) {
    const Instance& inst = plan.instance();
    const Route& route = plan.route(plan.route_of(c));
    const auto k = idx(plan.pos_of(c));
    const int prev = k == 0 ? 0 : route[k - 1];
    const int next = k + 1 == route.size() ? 0 : route[k + 1];
    return inst.dist(prev, c) + inst.dist(c, next) - inst.dist(prev, next);
}

std::vector<int> pick_random(const std::vector<int>& routed, int count, std::mt19937& rng) {
    std::vector<int> pool = routed;
    std::shuffle(pool.begin(), pool.end(), rng);
    pool.resize(idx(count));
    return pool;
}

std::vector<int> pick_worst(const RoutePlan& plan, const std::vector<int>& routed, int count, std::mt19937& rng) {
    std::vector<std::pair<double, int>> pool;
    pool.reserve(routed.size());
    for (const int c : routed) pool.emplace_back(-removal_saving(plan, c), c);
    std::sort(pool.begin(), pool.end());  // largest saving first, ties by id
    std::vector<int> out;
    while (static_cast<int>(out.size()) < count) {
        const std::size_t i = biased_index(pool.size(), kWorstRandomness, rng);
        out.push_back(pool[i].second);
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return out;
}

std::vector<int> pick_shaw(const Instance& inst, const std::vector<int>& routed, int count, std::mt19937& rng) {
    // Relatedness of Ropke and Pisinger with weights 9 (distance), 3 (start of window) and 2 (demand), each term
    // scaled to about [0, 1]. Lower means more related.
    double max_dist = 0.0;
    for (int c = 1; c <= inst.num_customers(); ++c) max_dist = std::max(max_dist, 2.0 * inst.dist(0, c));
    const double horizon = std::max(inst.due[0] - inst.ready[0], 1.0);
    const double cap = std::max(inst.capacity, 1);
    auto related = [&](int a, int b) {
        return 9.0 * inst.dist(a, b) / max_dist + 3.0 * std::abs(inst.ready[idx(a)] - inst.ready[idx(b)]) / horizon +
               2.0 * std::abs(inst.demand[idx(a)] - inst.demand[idx(b)]) / cap;
    };

    std::vector<int> pool = routed;
    std::uniform_int_distribution<std::size_t> first(0, pool.size() - 1);
    const std::size_t seed_at = first(rng);
    std::vector<int> out{pool[seed_at]};
    pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(seed_at));
    while (static_cast<int>(out.size()) < count) {
        std::uniform_int_distribution<std::size_t> pick(0, out.size() - 1);
        const int anchor = out[pick(rng)];
        std::sort(pool.begin(), pool.end(), [&](int a, int b) {
            const double ra = related(anchor, a);
            const double rb = related(anchor, b);
            return ra != rb ? ra < rb : a < b;
        });
        const std::size_t i = biased_index(pool.size(), kShawRandomness, rng);
        out.push_back(pool[i]);
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return out;
}

// Cheapest feasible way to put one customer into one route.
struct Insertion {
    double delta = std::numeric_limits<double>::infinity();
    int pos = -1;
    [[nodiscard]] bool feasible() const { return pos >= 0; }
};

Insertion best_insertion(const RoutePlan& plan, int r, int c, double route_before) {
    const Instance& inst = plan.instance();
    const Segment node = Segment::node(inst, c);
    const int m = plan.route_size(r);
    if (plan.whole(r).load + inst.demand[idx(c)] > inst.capacity) return {};
    Insertion best;
    for (int k = 0; k <= m; ++k) {
        const Segment s = Segment::join(inst, plan.prefix(r, k), node, plan.suffix(r, k));
        if (!s.feasible(inst)) continue;
        const double delta = route_cost(s, m + 1) - route_before;
        if (delta < best.delta - kEpsilon) best = {delta, k};
    }
    return best;
}

}  // namespace

std::string_view name(Destroy op) {
    switch (op) {
        case Destroy::kRandom:
            return "random";
        case Destroy::kWorst:
            return "worst";
        case Destroy::kShaw:
            return "shaw";
        case Destroy::kRoute:
            return "route";
    }
    return "?";
}

std::string_view name(Repair op) {
    switch (op) {
        case Repair::kGreedy:
            return "greedy";
        case Repair::kRegret2:
            return "regret-2";
        case Repair::kRegret3:
            return "regret-3";
    }
    return "?";
}

void destroy(State& state, Destroy op, int count, std::mt19937& rng) {
    const std::vector<int> routed = routed_customers(state.plan);
    if (routed.empty()) return;
    count = std::clamp(count, 1, static_cast<int>(routed.size()));
    std::vector<int> removed;
    switch (op) {
        case Destroy::kRandom:
            removed = pick_random(routed, count, rng);
            break;
        case Destroy::kWorst:
            removed = pick_worst(state.plan, routed, count, rng);
            break;
        case Destroy::kShaw:
            removed = pick_shaw(state.plan.instance(), routed, count, rng);
            break;
        case Destroy::kRoute: {
            std::uniform_int_distribution<int> pick(0, state.plan.num_routes() - 1);
            removed = state.plan.route(pick(rng));
            break;
        }
    }
    remove_customers(state, removed);
}

void repair(State& state, Repair op, int max_vehicles) {
    RoutePlan& plan = state.plan;
    const Instance& inst = plan.instance();
    std::vector<int>& open = state.unassigned;
    std::sort(open.begin(), open.end());
    const int k_regret = op == Repair::kRegret2 ? 2 : op == Repair::kRegret3 ? 3 : 1;

    // Cost of each customer on a route of its own, if that route is feasible.
    const Segment depot = Segment::node(inst, 0);
    std::vector<double> alone(open.size(), std::numeric_limits<double>::infinity());
    for (std::size_t u = 0; u < open.size(); ++u) {
        const Segment s = Segment::join(inst, depot, Segment::node(inst, open[u]), depot);
        if (s.feasible(inst)) alone[u] = route_cost(s, 1);
    }

    // table[u][r]: best insertion of open[u] into route r. A column is refreshed only when its route changes.
    std::vector<double> before(idx(plan.num_routes()));
    for (int r = 0; r < plan.num_routes(); ++r) before[idx(r)] = route_cost(plan.whole(r), plan.route_size(r));
    std::vector<std::vector<Insertion>> table(open.size(), std::vector<Insertion>(idx(plan.num_routes())));
    for (std::size_t u = 0; u < open.size(); ++u) {
        for (int r = 0; r < plan.num_routes(); ++r) table[u][idx(r)] = best_insertion(plan, r, open[u], before[idx(r)]);
    }
    std::vector<char> placed(open.size(), 0);

    std::vector<double> costs;
    while (true) {
        const bool may_open = plan.num_vehicles() < max_vehicles;
        std::size_t chosen = open.size();
        int chosen_route = -1;  // -1 means a new route
        double chosen_key = -std::numeric_limits<double>::infinity();
        double chosen_delta = std::numeric_limits<double>::infinity();

        for (std::size_t u = 0; u < open.size(); ++u) {
            if (placed[u] != 0) continue;
            costs.clear();
            int best_r = -1;
            double best_delta = std::numeric_limits<double>::infinity();
            for (int r = 0; r < plan.num_routes(); ++r) {
                const Insertion& ins = table[u][idx(r)];
                if (!ins.feasible()) continue;
                costs.push_back(ins.delta);
                if (ins.delta < best_delta - kEpsilon) {
                    best_delta = ins.delta;
                    best_r = r;
                }
            }
            if (may_open && std::isfinite(alone[u])) {
                costs.push_back(alone[u]);
                if (alone[u] < best_delta - kEpsilon) {
                    best_delta = alone[u];
                    best_r = -1;
                }
            }
            if (costs.empty()) continue;

            double key = -best_delta;  // greedy: cheapest first
            if (k_regret > 1) {
                std::sort(costs.begin(), costs.end());
                key = 0.0;
                for (int i = 1; i < k_regret; ++i) {
                    // A customer with few places left gets a large regret, so it is placed before it runs out.
                    key += (idx(i) < costs.size() ? costs[idx(i)] : kUnassignedCost) - costs[0];
                }
            }
            if (key > chosen_key + kEpsilon || (std::abs(key - chosen_key) <= kEpsilon && best_delta < chosen_delta)) {
                chosen = u;
                chosen_route = best_r;
                chosen_key = key;
                chosen_delta = best_delta;
            }
        }
        if (chosen == open.size()) break;  // nothing fits anywhere

        const int c = open[chosen];
        placed[chosen] = 1;
        int r = chosen_route;
        if (r < 0) {
            r = plan.add_route({c});
            before.push_back(0.0);
            for (auto& row : table) row.emplace_back();
        } else {
            Route route = plan.route(r);
            route.insert(route.begin() + table[chosen][idx(r)].pos, c);
            plan.set_route(r, std::move(route));
        }
        before[idx(r)] = route_cost(plan.whole(r), plan.route_size(r));
        for (std::size_t u = 0; u < open.size(); ++u) {
            if (placed[u] == 0) table[u][idx(r)] = best_insertion(plan, r, open[u], before[idx(r)]);
        }
    }

    std::vector<int> left;
    for (std::size_t u = 0; u < open.size(); ++u) {
        if (placed[u] == 0) left.push_back(open[u]);
    }
    open = std::move(left);
}

// ---------------------------------------------------------------------------------------------------------------
// The search
// ---------------------------------------------------------------------------------------------------------------

namespace {

template <std::size_t N>
std::size_t roulette(const std::array<double, N>& weights, std::mt19937& rng) {
    const double total = std::accumulate(weights.begin(), weights.end(), 0.0);
    std::uniform_real_distribution<double> unit(0.0, total);
    double x = unit(rng);
    for (std::size_t i = 0; i < N; ++i) {
        if (x < weights[i]) return i;
        x -= weights[i];
    }
    return N - 1;
}

int fleet_lower_bound(const Instance& inst) {
    const int demand = std::accumulate(inst.demand.begin(), inst.demand.end(), 0);
    return std::max(1, (demand + inst.capacity - 1) / inst.capacity);
}

}  // namespace

AlnsResult alns(const Instance& inst, const Solution& start, const AlnsOptions& opt) {
    if (std::none_of(opt.use_destroy.begin(), opt.use_destroy.end(), [](bool b) { return b; }) ||
        std::none_of(opt.use_repair.begin(), opt.use_repair.end(), [](bool b) { return b; })) {
        throw std::invalid_argument("alns: at least one destroy and one repair operator must be enabled");
    }
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(Clock::now() - t0).count(); };

    std::mt19937 rng(opt.seed);
    const LocalSearch local_search(inst);
    const int n = inst.num_customers();
    const int q_max = std::max(1, std::min({opt.max_removed, static_cast<int>(opt.max_removed_share * n), n}));
    const int q_min = std::clamp(opt.min_removed, 1, q_max);
    std::uniform_int_distribution<int> pick_count(q_min, q_max);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    const int lower_bound = fleet_lower_bound(inst);

    State best{RoutePlan(inst, start), {}};
    for (int c = 1; c <= n; ++c) {
        if (best.plan.route_of(c) < 0) best.unassigned.push_back(c);
    }
    if (!best.complete()) repair(best, Repair::kGreedy, std::numeric_limits<int>::max());

    AlnsResult result;
    for (std::size_t i = 0; i < kDestroyOperators.size(); ++i)
        result.destroy_weights[i] = opt.use_destroy[i] ? 1.0 : 0.0;
    for (std::size_t i = 0; i < kRepairOperators.size(); ++i) result.repair_weights[i] = opt.use_repair[i] ? 1.0 : 0.0;
    std::array<double, kDestroyOperators.size()> destroy_score{};
    std::array<double, kRepairOperators.size()> repair_score{};
    std::array<int, kDestroyOperators.size()> destroy_count{};
    std::array<int, kRepairOperators.size()> repair_count{};

    auto record = [&](long long iteration) {
        result.history.push_back({iteration, elapsed(), best.plan.num_vehicles(), best.plan.distance()});
    };
    record(0);

    const double t_start = -opt.start_worse * best.plan.distance() / std::log(opt.start_accept);
    long long iteration = 0;
    auto progress = [&] {
        double f = 0.0;
        if (opt.max_iterations > 0)
            f = std::max(f, static_cast<double>(iteration) / static_cast<double>(opt.max_iterations));
        if (opt.time_limit > 0.0) f = std::max(f, elapsed() / opt.time_limit);
        if (opt.max_iterations <= 0 && opt.time_limit <= 0.0) f = 1.0;  // no budget given: return the start
        return f;
    };

    State current = best;
    int max_vehicles = best.plan.num_vehicles();
    bool fleet_phase = false;
    long long last_gain = 0;
    std::size_t fewest_unassigned = 0;

    // Start a fleet round: the best solution without its smallest route, searched with one truck fewer.
    auto begin_fleet_round = [&] {
        fleet_phase = best.plan.num_vehicles() > lower_bound;
        current = best;
        max_vehicles = best.plan.num_vehicles();
        if (!fleet_phase) return;
        int smallest = 0;
        for (int r = 1; r < current.plan.num_routes(); ++r) {
            if (current.plan.route_size(r) < current.plan.route_size(smallest)) smallest = r;
        }
        const Route removed = current.plan.route(smallest);  // a copy: removal rewrites the route
        remove_customers(current, removed);
        max_vehicles = best.plan.num_vehicles() - 1;
        fewest_unassigned = current.unassigned.size();
        last_gain = iteration;
    };
    if (opt.fleet_share > 0.0) begin_fleet_round();

    while (true) {
        const double f = progress();
        if (f >= 1.0) break;
        if (fleet_phase && (f >= opt.fleet_share || iteration - last_gain >= opt.fleet_stall)) {
            fleet_phase = false;
            current = best;
            max_vehicles = best.plan.num_vehicles();
        }
        const double temperature = t_start * std::pow(opt.end_temperature_ratio, f);

        const std::size_t d = roulette(result.destroy_weights, rng);
        const std::size_t r = roulette(result.repair_weights, rng);
        State candidate = current;
        destroy(candidate, kDestroyOperators[d], pick_count(rng), rng);
        repair(candidate, kRepairOperators[r], max_vehicles);

        if (opt.local_search && candidate.complete() &&
            (candidate.plan.num_vehicles() < best.plan.num_vehicles() ||
             candidate.plan.distance() < best.plan.distance() * (1.0 + opt.local_search_threshold))) {
            local_search.run(candidate.plan, rng);
        }
        ++iteration;
        ++result.destroy_used[d];
        ++result.repair_used[r];
        ++destroy_count[d];
        ++repair_count[r];

        double score = 0.0;
        const double c_new = candidate.cost();
        const double c_cur = current.cost();
        if (candidate.complete() && c_new < best.cost() - kEpsilon) {
            score = opt.score_best;
            best = candidate;
            record(iteration);
            if (fleet_phase) {
                begin_fleet_round();
            } else {
                current = std::move(candidate);
            }
        } else if (c_new < c_cur - kEpsilon) {
            score = opt.score_better;
            if (candidate.unassigned.size() < fewest_unassigned) {
                fewest_unassigned = candidate.unassigned.size();
                last_gain = iteration;
            }
            current = std::move(candidate);
        } else if (c_new > c_cur + kEpsilon && unit(rng) < std::exp(-(c_new - c_cur) / temperature)) {
            score = opt.score_accepted;
            current = std::move(candidate);
        }
        destroy_score[d] += score;
        repair_score[r] += score;

        if (iteration % opt.segment_length == 0) {
            for (std::size_t i = 0; i < destroy_score.size(); ++i) {
                if (destroy_count[i] > 0) {
                    result.destroy_weights[i] = (1.0 - opt.reaction) * result.destroy_weights[i] +
                                                opt.reaction * destroy_score[i] / destroy_count[i];
                }
                // A floor keeps every enabled operator in play; disabled ones stay at zero.
                result.destroy_weights[i] = opt.use_destroy[i] ? std::max(result.destroy_weights[i], 0.05) : 0.0;
            }
            for (std::size_t i = 0; i < repair_score.size(); ++i) {
                if (repair_count[i] > 0) {
                    result.repair_weights[i] = (1.0 - opt.reaction) * result.repair_weights[i] +
                                               opt.reaction * repair_score[i] / repair_count[i];
                }
                result.repair_weights[i] = opt.use_repair[i] ? std::max(result.repair_weights[i], 0.05) : 0.0;
            }
            destroy_score.fill(0.0);
            repair_score.fill(0.0);
            destroy_count.fill(0);
            repair_count.fill(0);
        }
    }

    result.best = best.plan.to_solution();
    result.iterations = iteration;
    result.seconds = elapsed();
    return result;
}

}  // namespace vrp
