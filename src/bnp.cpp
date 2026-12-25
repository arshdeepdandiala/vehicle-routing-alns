#include "vrp/bnp.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <map>
#include <queue>
#include <utility>
#include <vector>

#include "vrp/evaluator.hpp"
#include "vrp/master.hpp"
#include "vrp/pricing.hpp"

namespace vrp {

namespace {

using Clock = std::chrono::steady_clock;
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr double kIntegrality = 1e-6;
constexpr double kHeuristicLabels = 30000;  // label budget of one heuristic pricing call

double seconds_since(Clock::time_point start) {
    return std::chrono::duration<double>(Clock::now() - start).count();
}

// A branching decision on the arc flow x_ij = sum of lambda_r over routes r that use arc (i, j).
struct Decision {
    int i;
    int j;
    bool one;  // x_ij = 1 (else x_ij = 0)
};

struct Node {
    std::vector<Decision> decisions;
    int min_vehicles;
    int max_vehicles;
    double bound;  // lower bound inherited from the parent, tightened when the node is solved
    int depth;
};

struct ByBound {
    bool operator()(const Node& a, const Node& b) const { return a.bound > b.bound; }
};

// x_ij = 0 removes the arc. x_ij = 1 removes every other arc out of i and into j (the depot excepted, since many
// routes leave and enter it), and the reverse arc j -> i, which would close a two-customer cycle.
ArcFilter make_filter(int num_nodes, const std::vector<Decision>& decisions) {
    ArcFilter filter(num_nodes);
    for (const Decision& d : decisions) {
        if (!d.one) {
            filter.forbid(d.i, d.j);
            continue;
        }
        for (int k = 0; k < num_nodes; ++k) {
            if (d.i != 0 && k != d.j) filter.forbid(d.i, k);
            if (d.j != 0 && k != d.i) filter.forbid(k, d.j);
        }
        if (d.i != 0 && d.j != 0) filter.forbid(d.j, d.i);
    }
    return filter;
}

enum class CgStatus { kConverged, kPruned, kInfeasible, kTimeLimit };

struct CgOutcome {
    CgStatus status = CgStatus::kTimeLimit;
    double bound = -kInfinity;
    MasterProblem::LpSolution lp;
};

class BranchAndPrice {
public:
    BranchAndPrice(const Instance& instance, const BnpOptions& options)
        : inst_(instance),
          options_(options),
          start_(Clock::now()),
          deadline_(start_ +
                    std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(options.time_limit))),
          fleet_(options.max_vehicles > 0 ? options.max_vehicles : instance.fleet_size),
          cost_(options.objective == BoundObjective::kDistance ? ColumnCost{1.0, 0.0} : ColumnCost{0.0, 1.0}),
          master_(instance, cost_, fleet_),
          pricer_(instance, options.ng_size) {}

    BnpResult run();

private:
    // Objective value of a feasible plan with at most fleet_ routes, +inf otherwise.
    double plan_value(const Solution& plan) const {
        const Evaluation eval = evaluate(inst_, plan);
        if (!eval.feasible || eval.vehicles > fleet_) return kInfinity;
        return options_.objective == BoundObjective::kDistance ? eval.distance : static_cast<double>(eval.vehicles);
    }

    void offer_plan(const std::vector<Route>& routes) {
        Solution plan = remove_repeat_visits(routes, inst_.num_customers());
        const double value = plan_value(plan);
        if (value < upper_bound_ - 1e-9) {
            upper_bound_ = value;
            best_ = std::move(plan);
        }
    }

    // A node can be closed once its bound reaches the best plan. The fleet count is an integer, so a bound of
    // 17.2 trucks already rules out anything better than an 18-truck plan.
    bool can_prune(double bound) const {
        if (options_.objective == BoundObjective::kVehicles) return std::ceil(bound - 1e-6) >= upper_bound_ - 1e-9;
        return bound >= upper_bound_ - 1e-6;
    }

    CgOutcome column_generation(const ArcFilter& filter, int min_vehicles, int max_vehicles, double parent_bound);
    std::vector<Node> branch(const Node& node, const CgOutcome& outcome);

    const Instance& inst_;
    const BnpOptions& options_;
    Clock::time_point start_;
    Clock::time_point deadline_;
    int fleet_;
    ColumnCost cost_;
    MasterProblem master_;
    Pricer pricer_;
    double upper_bound_ = kInfinity;
    std::optional<Solution> best_;
    int lp_solves_ = 0;
    double pricing_seconds_ = 0.0;
};

CgOutcome BranchAndPrice::column_generation(const ArcFilter& filter, int min_vehicles, int max_vehicles,
                                            double parent_bound) {
    CgOutcome out;
    out.bound = parent_bound;
    master_.set_node(filter, min_vehicles, max_vehicles);

    PricingOptions heuristic;
    heuristic.heuristic = true;
    heuristic.max_labels = static_cast<long long>(kHeuristicLabels);
    heuristic.max_routes = options_.max_routes_per_pricing;
    PricingOptions exact;
    exact.max_routes = options_.max_routes_per_pricing;
    exact.deadline = deadline_;

    while (true) {
        if (Clock::now() > deadline_) return out;
        out.lp = master_.solve();
        ++lp_solves_;
        if (!out.lp.optimal) return out;  // should not happen: the artificials keep the LP feasible and bounded

        const auto pricing_start = Clock::now();
        PricingResult priced = pricer_.solve(out.lp.duals, cost_, filter, heuristic);
        bool added = false;
        for (const PricedRoute& route : priced.routes) added = master_.add_route(route.customers) || added;
        if (!added) {
            priced = pricer_.solve(out.lp.duals, cost_, filter, exact);
            pricing_seconds_ += seconds_since(pricing_start);
            if (!priced.complete) return out;

            // Lagrangian bound: at most max_vehicles routes, each at least min_reduced_cost below the LP's prices.
            const double min_rc = std::min(0.0, priced.min_reduced_cost);
            double lagrangian = out.lp.objective + static_cast<double>(max_vehicles) * min_rc;
            if (options_.objective == BoundObjective::kVehicles && std::abs(out.lp.duals.fleet) < 1e-12) {
                lagrangian = std::max(lagrangian, out.lp.objective / (1.0 - min_rc));  // Farley (1990)
            }
            out.bound = std::max(out.bound, lagrangian);

            for (const PricedRoute& route : priced.routes) added = master_.add_route(route.customers) || added;
            if (priced.min_reduced_cost >= -exact.tolerance || !added) {
                if (out.lp.artificial > 1e-6) {
                    out.status = CgStatus::kInfeasible;
                    out.bound = kInfinity;
                    return out;
                }
                if (priced.min_reduced_cost >= -exact.tolerance) out.bound = std::max(out.bound, out.lp.objective);
                out.status = can_prune(out.bound) ? CgStatus::kPruned : CgStatus::kConverged;
                return out;
            }
            if (can_prune(out.bound)) {
                out.status = CgStatus::kPruned;
                return out;
            }
        } else {
            pricing_seconds_ += seconds_since(pricing_start);
        }
    }
}

std::vector<Node> BranchAndPrice::branch(const Node& node, const CgOutcome& outcome) {
    const auto& routes = master_.routes();
    const auto& lambda = outcome.lp.lambda;

    double vehicles = 0.0;
    for (double v : lambda) vehicles += v;
    const double frac_vehicles = vehicles - std::floor(vehicles);
    if (frac_vehicles > kIntegrality && frac_vehicles < 1.0 - kIntegrality) {
        Node down = node;
        down.max_vehicles = static_cast<int>(std::floor(vehicles));
        Node up = node;
        up.min_vehicles = static_cast<int>(std::ceil(vehicles));
        down.bound = up.bound = outcome.bound;
        ++down.depth;
        ++up.depth;
        return {down, up};
    }

    std::map<std::pair<int, int>, double> flow;
    for (std::size_t r = 0; r < routes.size(); ++r) {
        if (lambda[r] <= kIntegrality) continue;
        int prev = 0;
        for (int customer : routes[r]) {
            flow[{prev, customer}] += lambda[r];
            prev = customer;
        }
        flow[{prev, 0}] += lambda[r];
    }
    std::pair<int, int> arc{-1, -1};
    double closest = 1.0;
    for (const auto& [a, x] : flow) {
        const double frac = x - std::floor(x);
        if (frac <= kIntegrality || frac >= 1.0 - kIntegrality) continue;
        if (std::abs(frac - 0.5) < closest) {
            closest = std::abs(frac - 0.5);
            arc = a;
        }
    }
    if (arc.first < 0) {  // integral: the LP picked whole routes, so this node's best plan is known
        std::vector<Route> chosen;
        for (std::size_t r = 0; r < routes.size(); ++r) {
            if (lambda[r] > 0.5) chosen.push_back(routes[r]);
        }
        offer_plan(chosen);
        return {};
    }
    Node zero = node;
    zero.decisions.push_back(Decision{arc.first, arc.second, false});
    Node one = node;
    one.decisions.push_back(Decision{arc.first, arc.second, true});
    zero.bound = one.bound = outcome.bound;
    ++zero.depth;
    ++one.depth;
    return {zero, one};
}

BnpResult BranchAndPrice::run() {
    BnpResult result;
    const int n = inst_.num_customers();
    for (int i = 1; i <= n; ++i) master_.add_route(Route{i});
    if (options_.incumbent) {
        const double value = plan_value(*options_.incumbent);
        if (value < kInfinity) {
            upper_bound_ = value;
            best_ = options_.incumbent;
        }
        for (const Route& route : options_.incumbent->routes) master_.add_route(route);
    }

    // Root node: column generation, then rounds of subset-row cuts while they still move the bound.
    Node root{{}, 0, fleet_, -kInfinity, 0};
    const ArcFilter root_filter = make_filter(inst_.num_nodes(), {});
    CgOutcome root_out = column_generation(root_filter, 0, fleet_, -kInfinity);
    result.root_bound_without_cuts = root_out.bound;
    std::vector<std::array<int, 3>> cuts;
    int stalled = 0;
    for (int round = 0; round < options_.cut_rounds && root_out.status == CgStatus::kConverged; ++round) {
        const int room = std::min(options_.cuts_per_round, options_.max_cuts - static_cast<int>(cuts.size()));
        if (room <= 0) break;
        const auto found =
            separate_subset_rows(master_.routes(), root_out.lp.lambda, n, options_.min_violation, room, cuts);
        if (found.empty()) break;
        for (const auto& cut : found) {
            master_.add_subset_row(cut);
            cuts.push_back(cut);
        }
        const double before = root_out.lp.objective;
        root_out = column_generation(root_filter, 0, fleet_, root_out.bound);
        if (options_.verbose) {
            std::fprintf(stderr, "cut round %d: %zu cuts, LP %.3f -> %.3f, bound %.3f, t %.1f\n", round + 1,
                         cuts.size(), before, root_out.lp.objective, root_out.bound, seconds_since(start_));
        }
        stalled = root_out.lp.objective - before < 1e-4 * std::max(1.0, std::abs(before)) ? stalled + 1 : 0;
        if (stalled >= 2) break;
    }
    result.cuts = static_cast<int>(cuts.size());
    result.root_seconds = seconds_since(start_);
    result.root_iterations = lp_solves_;
    result.root_lp = root_out.lp.objective;
    result.root_bound = root_out.bound;
    if (options_.objective == BoundObjective::kDistance) {
        result.root_bound = std::max(result.root_bound, 0.0);
        result.root_bound_without_cuts = std::max(result.root_bound_without_cuts, 0.0);
    }
    result.root_converged = root_out.status != CgStatus::kTimeLimit;

    if (options_.integer_heuristic_time > 0.0 && root_out.lp.optimal) {
        const double remaining = options_.time_limit - seconds_since(start_);
        const double budget = std::min(options_.integer_heuristic_time, remaining);
        if (budget > 0.1) {
            std::vector<Route> chosen;
            for (int r : master_.solve_integer(budget)) chosen.push_back(master_.routes()[static_cast<std::size_t>(r)]);
            if (!chosen.empty()) offer_plan(chosen);
        }
    }

    std::priority_queue<Node, std::vector<Node>, ByBound> open;
    int nodes = 1;
    if (root_out.status == CgStatus::kTimeLimit) {
        root.bound = root_out.bound;
        open.push(root);
    } else if (root_out.status == CgStatus::kConverged && !can_prune(root_out.bound)) {
        if (options_.branching) {
            for (Node& child : branch(root, root_out)) open.push(std::move(child));
        } else {
            branch(root, root_out);  // records the plan if the root LP is integral
            root.bound = root_out.bound;
            if (!can_prune(root.bound)) open.push(root);
        }
    }

    while (options_.branching && !open.empty() && Clock::now() < deadline_ && root_out.status != CgStatus::kTimeLimit) {
        Node node = open.top();
        open.pop();
        if (can_prune(node.bound)) continue;
        const CgOutcome out = column_generation(make_filter(inst_.num_nodes(), node.decisions), node.min_vehicles,
                                                node.max_vehicles, node.bound);
        ++nodes;
        if (options_.verbose) {
            std::fprintf(stderr, "node %d depth %d bound %.3f ub %.3f open %zu cols %zu t %.1f\n", nodes, node.depth,
                         out.bound, upper_bound_, open.size(), master_.routes().size(), seconds_since(start_));
        }
        if (out.status == CgStatus::kTimeLimit) {
            node.bound = std::max(node.bound, out.bound);
            open.push(node);
            break;
        }
        if (out.status != CgStatus::kConverged) continue;
        for (Node& child : branch(node, out)) {
            if (!can_prune(child.bound)) open.push(std::move(child));
        }
    }
    // Drop nodes that a later plan has made useless, so the bound below is the true frontier.
    std::vector<Node> frontier;
    while (!open.empty()) {
        if (!can_prune(open.top().bound)) frontier.push_back(open.top());
        open.pop();
    }

    double lower = upper_bound_;
    for (const Node& node : frontier) lower = std::min(lower, node.bound);
    if (options_.objective == BoundObjective::kDistance) {
        lower = std::max(lower, 0.0);  // before the first exact pricing the only bound is that distance is positive
    } else {
        // The trucks must at least carry the total demand, a bound that holds even when the root times out.
        int demand = 0;
        for (int q : inst_.demand) demand += q;
        const double capacity_bound = std::ceil(static_cast<double>(demand) / static_cast<double>(inst_.capacity));
        lower = std::max(std::ceil(lower - 1e-6), std::min(capacity_bound, upper_bound_));
    }

    result.lower_bound = lower;
    result.upper_bound = upper_bound_;
    result.best = best_;
    result.optimal = std::isfinite(upper_bound_) && (frontier.empty() || lower >= upper_bound_ - 1e-9);
    result.nodes = nodes;
    result.open_nodes = static_cast<int>(frontier.size());
    result.columns = static_cast<int>(master_.routes().size());
    result.seconds = seconds_since(start_);
    result.pricing_seconds = pricing_seconds_;
    if (result.optimal) {
        result.status = "optimal";
        result.lower_bound = upper_bound_;
        result.open_nodes = 0;
    } else if (frontier.empty()) {
        result.status = "infeasible";
    } else if (root_out.status == CgStatus::kTimeLimit) {
        result.status = "root time limit";
    } else {
        result.status = options_.branching ? "time limit" : "root only";
    }
    return result;
}

}  // namespace

std::vector<std::array<int, 3>> separate_subset_rows(const std::vector<Route>& routes,
                                                     const std::vector<double>& lambda, int num_customers,
                                                     double min_violation, int max_cuts,
                                                     const std::vector<std::array<int, 3>>& existing) {
    // Visit counts of the routes in the LP solution, stored customer-major so the inner loop runs along memory.
    std::vector<std::size_t> used;
    for (std::size_t r = 0; r < routes.size(); ++r) {
        if (lambda[r] > 1e-6) used.push_back(r);
    }
    const std::size_t m = used.size();
    const auto nodes = static_cast<std::size_t>(num_customers) + 1;
    std::vector<int> count(nodes * m, 0);
    std::vector<double> weight(m);
    std::vector<char> fractional(nodes, 0);
    for (std::size_t u = 0; u < m; ++u) {
        weight[u] = lambda[used[u]];
        const bool frac = weight[u] < 1.0 - 1e-6;
        for (int c : routes[used[u]]) {
            ++count[static_cast<std::size_t>(c) * m + u];
            if (frac) fractional[static_cast<std::size_t>(c)] = 1;
        }
    }
    // A cut can only be violated through fractional routes, so only their customers are candidates.
    std::vector<int> candidates;
    for (int c = 1; c <= num_customers; ++c) {
        if (fractional[static_cast<std::size_t>(c)] != 0) candidates.push_back(c);
    }

    std::vector<std::pair<double, std::array<int, 3>>> violated;
    std::vector<int> pair_count(m);
    for (std::size_t a = 0; a < candidates.size(); ++a) {
        const int* ci = &count[static_cast<std::size_t>(candidates[a]) * m];
        for (std::size_t b = a + 1; b < candidates.size(); ++b) {
            const int* cj = &count[static_cast<std::size_t>(candidates[b]) * m];
            bool any = false;
            for (std::size_t u = 0; u < m; ++u) {
                pair_count[u] = ci[u] + cj[u];
                any = any || pair_count[u] > 0;
            }
            if (!any) continue;
            for (std::size_t c = b + 1; c < candidates.size(); ++c) {
                const int* ck = &count[static_cast<std::size_t>(candidates[c]) * m];
                double lhs = 0.0;
                for (std::size_t u = 0; u < m; ++u) lhs += static_cast<double>((pair_count[u] + ck[u]) / 2) * weight[u];
                if (lhs > 1.0 + min_violation) {
                    violated.push_back({lhs, {candidates[a], candidates[b], candidates[c]}});
                }
            }
        }
    }
    std::sort(violated.begin(), violated.end(), [](const auto& x, const auto& y) { return x.first > y.first; });

    std::vector<std::array<int, 3>> chosen;
    std::vector<int> uses(nodes, 0);
    for (const auto& [lhs, cut] : violated) {
        if (static_cast<int>(chosen.size()) >= max_cuts) break;
        if (std::find(existing.begin(), existing.end(), cut) != existing.end()) continue;
        if (std::any_of(cut.begin(), cut.end(), [&](int c) { return uses[static_cast<std::size_t>(c)] >= 5; }))
            continue;
        for (int c : cut) ++uses[static_cast<std::size_t>(c)];
        chosen.push_back(cut);
    }
    return chosen;
}

Solution remove_repeat_visits(const std::vector<Route>& routes, int num_customers) {
    std::vector<char> seen(static_cast<std::size_t>(num_customers) + 1, 0);
    Solution plan;
    for (const Route& route : routes) {
        Route kept;
        for (int customer : route) {
            if (seen[static_cast<std::size_t>(customer)] != 0) continue;
            seen[static_cast<std::size_t>(customer)] = 1;
            kept.push_back(customer);
        }
        if (!kept.empty()) plan.routes.push_back(std::move(kept));
    }
    return plan;
}

BnpResult branch_and_price(const Instance& instance, const BnpOptions& options) {
    BranchAndPrice search(instance, options);
    return search.run();
}

}  // namespace vrp
