#include "vrp/instance.hpp"

#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace vrp {

namespace {

bool contains(std::string_view line, std::string_view token) {
    return line.find(token) != std::string_view::npos;
}

bool is_blank(std::string_view line) {
    return line.find_first_not_of(" \t\r") == std::string_view::npos;
}

std::string trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r");
    return std::string(s.substr(first, last - first + 1));
}

[[noreturn]] void fail(const std::string& what) {
    throw std::runtime_error("Solomon instance: " + what);
}

}  // namespace

void Instance::build_distances(DistanceRounding rounding) {
    const auto n = static_cast<std::size_t>(num_nodes());
    rounding_ = rounding;
    dist_.assign(n * n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            double d = std::hypot(x[i] - x[j], y[i] - y[j]);
            if (rounding == DistanceRounding::kTruncateOneDecimal) d = std::floor(d * 10.0) / 10.0;
            dist_[i * n + j] = d;
        }
    }
}

Instance read_solomon(std::istream& in, DistanceRounding rounding) {
    Instance inst;
    std::string line;

    // Name: first non-blank line.
    while (std::getline(in, line) && is_blank(line)) {
    }
    if (!in) fail("empty input");
    inst.name = trim(line);

    // Vehicle block: the line after the "NUMBER ... CAPACITY" header.
    bool vehicles_read = false;
    while (std::getline(in, line)) {
        if (contains(line, "NUMBER") && contains(line, "CAPACITY")) {
            while (std::getline(in, line) && is_blank(line)) {
            }
            std::istringstream row(line);
            if (!(row >> inst.fleet_size >> inst.capacity)) fail("cannot read fleet size and capacity");
            vehicles_read = true;
            break;
        }
    }
    if (!vehicles_read) fail("missing VEHICLE block");
    if (inst.fleet_size <= 0 || inst.capacity <= 0) fail("fleet size and capacity must be positive");

    // Customer block: rows after the "CUST NO." header.
    bool header_seen = false;
    while (std::getline(in, line)) {
        if (contains(line, "CUST NO")) {
            header_seen = true;
            break;
        }
    }
    if (!header_seen) fail("missing CUSTOMER block");

    while (std::getline(in, line)) {
        if (is_blank(line)) continue;
        std::istringstream row(line);
        int id = 0;
        int q = 0;
        double cx = 0;
        double cy = 0;
        double e = 0;
        double l = 0;
        double s = 0;
        if (!(row >> id >> cx >> cy >> q >> e >> l >> s)) fail("malformed customer row: '" + trim(line) + "'");
        if (id != inst.num_nodes()) fail("customer ids must run 0, 1, 2, ... (got " + std::to_string(id) + ")");
        if (q < 0 || s < 0 || l < e) fail("invalid data for customer " + std::to_string(id));
        inst.x.push_back(cx);
        inst.y.push_back(cy);
        inst.demand.push_back(q);
        inst.ready.push_back(e);
        inst.due.push_back(l);
        inst.service.push_back(s);
    }
    if (inst.num_nodes() < 2) fail("need a depot and at least one customer");
    if (inst.demand[0] != 0) fail("depot demand must be 0");

    inst.build_distances(rounding);
    return inst;
}

Instance read_solomon_file(const std::filesystem::path& path, DistanceRounding rounding) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot open instance file: " + path.string());
    return read_solomon(in, rounding);
}

}  // namespace vrp
