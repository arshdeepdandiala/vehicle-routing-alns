#include "vrp/master.hpp"

#include <Highs.h>

#include <cstddef>
#include <map>
#include <stdexcept>

namespace vrp {

namespace {

constexpr double kInf = 1e30;  // HiGHS treats >= 1e20 as infinite

void quiet(Highs& highs) {
    highs.setOptionValue("output_flag", false);
    highs.setOptionValue("threads", 1);
}

}  // namespace

bool uses_forbidden_arc(const Route& route, const ArcFilter& filter) {
    int prev = 0;
    for (int customer : route) {
        if (!filter.allowed(prev, customer)) return true;
        prev = customer;
    }
    return !filter.allowed(prev, 0);
}

MasterProblem::MasterProblem(const Instance& instance, ColumnCost cost, int max_vehicles)
    : instance_(instance), cost_(cost), highs_(std::make_unique<Highs>()) {
    quiet(*highs_);
    highs_->setOptionValue("solver", "simplex");
    const int n = instance.num_customers();
    for (int i = 1; i <= n; ++i) highs_->addRow(1.0, kInf, 0, nullptr, nullptr);
    highs_->addRow(0.0, static_cast<double>(max_vehicles), 0, nullptr, nullptr);

    for (int i = 0; i <= n; ++i) {  // art_1..art_n on the cover rows, then art_K on the fleet row
        const HighsInt row = i;
        const double one = 1.0;
        highs_->addCol(kArtificialCost, 0.0, kInf, 1, &row, &one);
    }
    first_route_column_ = n + 1;
}

MasterProblem::~MasterProblem() = default;

double MasterProblem::route_cost(const Route& route) const {
    double distance = 0.0;
    int prev = 0;
    for (int customer : route) {
        distance += instance_.dist(prev, customer);
        prev = customer;
    }
    distance += instance_.dist(prev, 0);
    return cost_.per_route + cost_.per_distance * distance;
}

int MasterProblem::subset_row_coefficient(const std::array<int, 3>& customers, const Route& route) {
    int visits = 0;
    for (int c : route) visits += static_cast<int>(c == customers[0] || c == customers[1] || c == customers[2]);
    return visits / 2;
}

void MasterProblem::add_subset_row(const std::array<int, 3>& customers) {
    std::vector<HighsInt> index;
    std::vector<double> value;
    for (std::size_t r = 0; r < routes_.size(); ++r) {
        const int coefficient = subset_row_coefficient(customers, routes_[r]);
        if (coefficient == 0) continue;
        index.push_back(first_route_column_ + static_cast<HighsInt>(r));
        value.push_back(coefficient);
    }
    highs_->addRow(-kInf, 1.0, static_cast<HighsInt>(index.size()), index.data(), value.data());
    cuts_.push_back(customers);
}

bool MasterProblem::add_route(const Route& route) {
    if (route.empty() || !known_.insert(route).second) return false;
    std::map<HighsInt, double> visits;
    for (int customer : route) visits[customer - 1] += 1.0;
    const int n = instance_.num_customers();
    visits[n] = 1.0;  // the fleet row
    for (std::size_t k = 0; k < cuts_.size(); ++k) {
        const int coefficient = subset_row_coefficient(cuts_[k], route);
        if (coefficient > 0) visits[n + 1 + static_cast<HighsInt>(k)] = coefficient;
    }
    std::vector<HighsInt> index;
    std::vector<double> value;
    for (const auto& [row, count] : visits) {
        index.push_back(row);
        value.push_back(count);
    }
    const double c = route_cost(route);
    highs_->addCol(c, 0.0, kInf, static_cast<HighsInt>(index.size()), index.data(), value.data());
    routes_.push_back(route);
    costs_.push_back(c);
    return true;
}

void MasterProblem::set_node(const ArcFilter& filter, int min_vehicles, int max_vehicles) {
    const auto count = static_cast<HighsInt>(routes_.size());
    if (count > 0) {
        std::vector<double> lower(routes_.size(), 0.0);
        std::vector<double> upper(routes_.size());
        for (std::size_t r = 0; r < routes_.size(); ++r) upper[r] = uses_forbidden_arc(routes_[r], filter) ? 0.0 : kInf;
        highs_->changeColsBounds(first_route_column_, first_route_column_ + count - 1, lower.data(), upper.data());
    }
    highs_->changeRowBounds(instance_.num_customers(), static_cast<double>(min_vehicles),
                            static_cast<double>(max_vehicles));
}

MasterProblem::LpSolution MasterProblem::solve() {
    LpSolution out;
    if (highs_->run() != HighsStatus::kOk || highs_->getModelStatus() != HighsModelStatus::kOptimal) return out;
    const HighsSolution& sol = highs_->getSolution();
    const int n = instance_.num_customers();
    out.optimal = true;
    out.objective = highs_->getInfo().objective_function_value;
    out.lambda.assign(sol.col_value.begin() + first_route_column_, sol.col_value.end());
    for (int k = 0; k < first_route_column_; ++k) out.artificial += sol.col_value[static_cast<std::size_t>(k)];
    out.duals.customer.assign(static_cast<std::size_t>(n) + 1, 0.0);
    for (int i = 1; i <= n; ++i)
        out.duals.customer[static_cast<std::size_t>(i)] = sol.row_dual[static_cast<std::size_t>(i - 1)];
    out.duals.fleet = sol.row_dual[static_cast<std::size_t>(n)];
    out.duals.subset_rows.resize(cuts_.size());
    for (std::size_t k = 0; k < cuts_.size(); ++k) {
        out.duals.subset_rows[k] = SubsetRowDual{cuts_[k], sol.row_dual[static_cast<std::size_t>(n) + 1 + k]};
    }
    return out;
}

std::vector<int> MasterProblem::solve_integer(double time_limit) {
    HighsLp lp = highs_->getLp();
    // No artificials in an integer solution: every customer is covered by real routes.
    for (int k = 0; k < first_route_column_; ++k) lp.col_upper_[static_cast<std::size_t>(k)] = 0.0;
    lp.integrality_.assign(static_cast<std::size_t>(lp.num_col_), HighsVarType::kInteger);
    Highs mip;
    quiet(mip);
    mip.setOptionValue("time_limit", time_limit);
    mip.setOptionValue("mip_rel_gap", 1e-6);
    if (mip.passModel(lp) != HighsStatus::kOk) return {};
    mip.run();
    const HighsModelStatus status = mip.getModelStatus();
    if (status != HighsModelStatus::kOptimal && status != HighsModelStatus::kTimeLimit) return {};
    if (mip.getInfo().primal_solution_status != kSolutionStatusFeasible) return {};
    const auto& value = mip.getSolution().col_value;
    std::vector<int> chosen;
    for (std::size_t r = 0; r < routes_.size(); ++r) {
        if (value[r + static_cast<std::size_t>(first_route_column_)] > 0.5) chosen.push_back(static_cast<int>(r));
    }
    return chosen;
}

}  // namespace vrp
