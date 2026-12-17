#pragma once

#include <filesystem>
#include <istream>
#include <ostream>
#include <vector>

namespace vrp {

/// A route lists customer ids in visiting order; the depot (0) is implicit at both ends.
using Route = std::vector<int>;

struct Solution {
    std::vector<Route> routes;

    /// Number of non-empty routes, i.e. vehicles used.
    [[nodiscard]] int num_vehicles() const;
};

/// Reads routes from lines that start with "Route" and have the customer ids after the first ':'.
/// Accepts both the SINTEF ("Route  1 : 5 3 7") and the CVRPLIB ("Route #1: 5 3 7") layouts.
/// Other lines are ignored. Throws std::runtime_error on a malformed route line.
[[nodiscard]] Solution read_solution(std::istream& in);
[[nodiscard]] Solution read_solution_file(const std::filesystem::path& path);

/// Writes the CVRPLIB layout: one "Route #k: ..." line per non-empty route, then "Cost <distance>".
void write_solution(std::ostream& out, const Solution& solution, double distance);

}  // namespace vrp
