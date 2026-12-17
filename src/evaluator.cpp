#include "vrp/evaluator.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

namespace vrp {

RouteResult evaluate_route(const Instance& instance, std::span<const int> route) {
    RouteResult result;
    if (route.empty()) return result;

    // Vehicles leave the depot when it opens (e_0 = 0 in every Solomon instance).
    double time = instance.ready[0];
    int prev = 0;
    for (int customer : route) {
        result.distance += instance.dist(prev, customer);
        result.load += instance.demand[static_cast<std::size_t>(customer)];

        const double arrival = time + instance.travel_time(prev, customer);
        const double ready = instance.ready[static_cast<std::size_t>(customer)];
        const double start = std::max(arrival, ready);  // w_i: wait if early
        result.wait_time += start - arrival;
        if (start > instance.due[static_cast<std::size_t>(customer)] + kTimeTolerance) ++result.late_customers;

        time = start + instance.service[static_cast<std::size_t>(customer)];
        prev = customer;
    }
    result.distance += instance.dist(prev, 0);
    result.end_time = time + instance.travel_time(prev, 0);

    result.capacity_ok = result.load <= instance.capacity;
    result.depot_return_ok = result.end_time <= instance.due[0] + kTimeTolerance;
    return result;
}

Evaluation evaluate(const Instance& instance, const Solution& solution) {
    Evaluation eval;
    const int n = instance.num_customers();
    std::vector<int> visits(static_cast<std::size_t>(n) + 1, 0);

    auto violate = [&eval](std::string message) {
        eval.feasible = false;
        eval.violations.push_back(std::move(message));
    };

    // Visit-once (1) and valid ids. Bad ids are reported and the route is not simulated.
    std::vector<bool> route_ids_ok(solution.routes.size(), true);
    for (std::size_t k = 0; k < solution.routes.size(); ++k) {
        for (int id : solution.routes[k]) {
            if (id < 1 || id > n) {
                violate("route " + std::to_string(k + 1) + ": invalid customer id " + std::to_string(id));
                route_ids_ok[k] = false;
            } else {
                ++visits[static_cast<std::size_t>(id)];
            }
        }
    }
    for (int i = 1; i <= n; ++i) {
        const int count = visits[static_cast<std::size_t>(i)];
        if (count == 0) violate("customer " + std::to_string(i) + " is not visited");
        if (count > 1) violate("customer " + std::to_string(i) + " is visited " + std::to_string(count) + " times");
    }

    // Fleet size (2).
    eval.vehicles = solution.num_vehicles();
    if (eval.vehicles > instance.fleet_size) {
        violate("uses " + std::to_string(eval.vehicles) + " vehicles, fleet has " +
                std::to_string(instance.fleet_size));
    }

    // Capacity (3) and time windows (4)-(5), route by route.
    for (std::size_t k = 0; k < solution.routes.size(); ++k) {
        if (!route_ids_ok[k] || solution.routes[k].empty()) continue;
        const RouteResult r = evaluate_route(instance, solution.routes[k]);
        eval.distance += r.distance;
        const std::string tag = "route " + std::to_string(k + 1) + ": ";
        if (!r.capacity_ok) {
            violate(tag + "load " + std::to_string(r.load) + " exceeds capacity " + std::to_string(instance.capacity));
        }
        if (r.late_customers > 0) violate(tag + std::to_string(r.late_customers) + " customer(s) served late");
        if (!r.depot_return_ok) violate(tag + "returns to the depot after it closes");
    }
    return eval;
}

bool is_better(const Evaluation& a, const Evaluation& b) {
    if (a.vehicles != b.vehicles) return a.vehicles < b.vehicles;
    return a.distance < b.distance - kDistanceTolerance;
}

}  // namespace vrp
