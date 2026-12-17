#include "vrp/solution.hpp"

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>

namespace vrp {

int Solution::num_vehicles() const {
    return static_cast<int>(std::count_if(routes.begin(), routes.end(), [](const Route& r) { return !r.empty(); }));
}

Solution read_solution(std::istream& in) {
    Solution solution;
    std::string line;
    while (std::getline(in, line)) {
        const auto start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line.compare(start, 5, "Route") != 0) continue;
        const auto colon = line.find(':', start);
        if (colon == std::string::npos) throw std::runtime_error("route line without ':': '" + line + "'");

        std::istringstream ids(line.substr(colon + 1));
        Route route;
        int id = 0;
        while (ids >> id) route.push_back(id);
        ids.clear();
        std::string rest;
        if (ids >> rest) throw std::runtime_error("non-numeric customer id in route line: '" + line + "'");
        solution.routes.push_back(std::move(route));
    }
    return solution;
}

Solution read_solution_file(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open solution file: " + path.string());
    return read_solution(in);
}

void write_solution(std::ostream& out, const Solution& solution, double distance) {
    int k = 0;
    for (const auto& route : solution.routes) {
        if (route.empty()) continue;
        out << "Route #" << ++k << ':';
        for (int id : route) out << ' ' << id;
        out << '\n';
    }
    out << "Cost " << std::fixed << std::setprecision(2) << distance << '\n';
}

}  // namespace vrp
