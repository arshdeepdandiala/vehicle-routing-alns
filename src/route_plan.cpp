#include "vrp/route_plan.hpp"

#include <algorithm>
#include <utility>

#include "vrp/evaluator.hpp"

namespace vrp {

RoutePlan::RoutePlan(const Instance& instance)
    : inst_(&instance), route_of_(idx(instance.num_nodes()), -1), pos_of_(idx(instance.num_nodes()), -1) {}

RoutePlan::RoutePlan(const Instance& instance, const Solution& solution) : RoutePlan(instance) {
    for (const auto& r : solution.routes) {
        if (!r.empty()) add_route(r);
    }
}

Segment RoutePlan::whole(int r) const {
    return Segment::join(*inst_, prefix(r, 0), suffix(r, 0));
}

void RoutePlan::set_route(int r, Route route) {
    for (int c : routes_[idx(r)]) {
        if (route_of_[idx(c)] == r) {
            route_of_[idx(c)] = -1;
            pos_of_[idx(c)] = -1;
        }
    }
    routes_[idx(r)] = std::move(route);
    refresh(r);
}

int RoutePlan::add_route(Route route) {
    routes_.push_back(std::move(route));
    prefix_.emplace_back();
    suffix_.emplace_back();
    const int r = num_routes() - 1;
    refresh(r);
    return r;
}

void RoutePlan::drop_empty_routes() {
    std::vector<Route> kept;
    for (auto& r : routes_) {
        if (!r.empty()) kept.push_back(std::move(r));
    }
    routes_.clear();
    prefix_.clear();
    suffix_.clear();
    for (auto& r : kept) add_route(std::move(r));
}

void RoutePlan::refresh(int r) {
    const Instance& inst = *inst_;
    const Route& route = routes_[idx(r)];
    const std::size_t m = route.size();
    auto& pre = prefix_[idx(r)];
    auto& suf = suffix_[idx(r)];
    pre.resize(m + 1);
    suf.resize(m + 1);

    pre[0] = Segment::node(inst, 0);
    for (std::size_t k = 0; k < m; ++k) pre[k + 1] = Segment::join(inst, pre[k], Segment::node(inst, route[k]));
    suf[m] = Segment::node(inst, 0);
    for (std::size_t k = m; k-- > 0;) suf[k] = Segment::join(inst, Segment::node(inst, route[k]), suf[k + 1]);

    for (std::size_t k = 0; k < m; ++k) {
        route_of_[idx(route[k])] = r;
        pos_of_[idx(route[k])] = static_cast<int>(k);
    }
}

int RoutePlan::num_vehicles() const {
    return static_cast<int>(std::count_if(routes_.begin(), routes_.end(), [](const Route& r) { return !r.empty(); }));
}

double RoutePlan::distance() const {
    double total = 0.0;
    for (int r = 0; r < num_routes(); ++r) {
        if (!routes_[idx(r)].empty()) total += whole(r).distance;
    }
    return total;
}

double RoutePlan::cost() const {
    return kVehicleCost * num_vehicles() + distance();
}

bool RoutePlan::routes_feasible() const {
    for (int r = 0; r < num_routes(); ++r) {
        if (!routes_[idx(r)].empty() && !whole(r).feasible(*inst_)) return false;
    }
    return true;
}

Solution RoutePlan::to_solution() const {
    Solution s;
    for (const auto& r : routes_) {
        if (!r.empty()) s.routes.push_back(r);
    }
    return s;
}

double route_cost(const Segment& whole, int customers) {
    return customers == 0 ? 0.0 : kVehicleCost + whole.distance;
}

}  // namespace vrp
