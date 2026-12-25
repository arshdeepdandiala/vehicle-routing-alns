#pragma once

#include <array>
#include <memory>
#include <set>
#include <vector>

#include "vrp/instance.hpp"
#include "vrp/pricing.hpp"
#include "vrp/solution.hpp"

class Highs;

namespace vrp {

/// The restricted master problem of the column generation, the LP relaxation of a set-covering model over a
/// subset of routes R' (docs/branch-and-price.md):
///
///   min  sum_r cost_r lambda_r + M (sum_i art_i + art_K)
///   s.t. sum_r a_ir lambda_r + art_i >= 1                  for every customer i   (dual pi_i >= 0)
///        K_min <= sum_r lambda_r + art_K <= K_max                                 (dual mu)
///        sum_r floor(|S cap r| / 2) lambda_r <= 1          for every subset-row cut S   (dual sigma_S <= 0)
///        lambda, art >= 0
///
/// a_ir counts the visits of route r to i (ng-routes may visit twice). The artificial columns art keep every
/// branch-and-bound node feasible; a node whose converged LP still uses them is infeasible. Solved by HiGHS.
class MasterProblem {
public:
    /// Cost of an artificial unit: larger than any solution's cost, so an LP only uses one when it must.
    static constexpr double kArtificialCost = 1e5;

    MasterProblem(const Instance& instance, ColumnCost cost, int max_vehicles);
    ~MasterProblem();
    MasterProblem(const MasterProblem&) = delete;
    MasterProblem& operator=(const MasterProblem&) = delete;

    /// Adds a route as a column unless it is already there. Returns true if it was added.
    bool add_route(const Route& route);

    /// Adds the subset-row cut on three customers as a new row, with coefficients for the routes already there.
    void add_subset_row(const std::array<int, 3>& customers);
    [[nodiscard]] int num_subset_rows() const { return static_cast<int>(cuts_.size()); }

    /// floor(|S cap route| / 2), counting repeated visits.
    [[nodiscard]] static int subset_row_coefficient(const std::array<int, 3>& customers, const Route& route);

    /// Applies a branch-and-bound node: columns that use a forbidden arc get upper bound 0, and the fleet row
    /// gets [min_vehicles, max_vehicles].
    void set_node(const ArcFilter& filter, int min_vehicles, int max_vehicles);

    struct LpSolution {
        bool optimal = false;
        double objective = 0.0;
        std::vector<double> lambda;  // one value per route, in the order of routes()
        double artificial = 0.0;     // sum of the artificial columns
        PricingDuals duals;
    };
    [[nodiscard]] LpSolution solve();

    /// The restricted master as an integer program over the current columns and node (a primal heuristic).
    /// Returns the indices of the routes chosen, or an empty vector if HiGHS found no integer solution in time.
    [[nodiscard]] std::vector<int> solve_integer(double time_limit);

    [[nodiscard]] const std::vector<Route>& routes() const { return routes_; }
    [[nodiscard]] double route_cost(int r) const { return costs_[static_cast<std::size_t>(r)]; }
    [[nodiscard]] double route_cost(const Route& route) const;

private:
    const Instance& instance_;
    ColumnCost cost_;
    std::unique_ptr<Highs> highs_;
    std::vector<Route> routes_;
    std::vector<double> costs_;
    std::set<Route> known_;
    std::vector<std::array<int, 3>> cuts_;
    int first_route_column_;
};

/// True if the route (with the depot at both ends) uses an arc the filter forbids.
[[nodiscard]] bool uses_forbidden_arc(const Route& route, const ArcFilter& filter);

}  // namespace vrp
