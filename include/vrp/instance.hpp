#pragma once

#include <cstddef>
#include <filesystem>
#include <istream>
#include <string>
#include <vector>

namespace vrp {

/// How travel distances are computed from coordinates.
///
/// kNone is the convention of the SINTEF best-known solutions: Euclidean distance in double precision.
/// kTruncateOneDecimal is the convention of CVRPLIB and many exact methods: each arc truncated to one decimal.
enum class DistanceRounding { kNone, kTruncateOneDecimal };

/// A VRPTW instance in Solomon's format. Node 0 is the depot, nodes 1..n are customers.
///
/// Symbols follow docs/plan.md: q = demand, [e, l] = [ready, due], s = service, c = distance, t = travel time.
/// Travel time equals distance, as in the Solomon benchmark.
struct Instance {
    std::string name;
    int fleet_size = 0;  // |K|
    int capacity = 0;    // Q

    std::vector<double> x;
    std::vector<double> y;
    std::vector<int> demand;      // q_i
    std::vector<double> ready;    // e_i
    std::vector<double> due;      // l_i
    std::vector<double> service;  // s_i

    [[nodiscard]] int num_nodes() const { return static_cast<int>(x.size()); }
    [[nodiscard]] int num_customers() const { return num_nodes() - 1; }

    /// c_ij. Call build_distances() first (the readers do).
    [[nodiscard]] double dist(int i, int j) const {
        return dist_[static_cast<std::size_t>(i) * static_cast<std::size_t>(num_nodes()) + static_cast<std::size_t>(j)];
    }
    /// t_ij, equal to c_ij in the Solomon benchmark.
    [[nodiscard]] double travel_time(int i, int j) const { return dist(i, j); }

    [[nodiscard]] DistanceRounding rounding() const { return rounding_; }

    /// Fills the distance matrix from the coordinates.
    void build_distances(DistanceRounding rounding = DistanceRounding::kNone);

private:
    std::vector<double> dist_;
    DistanceRounding rounding_ = DistanceRounding::kNone;
};

/// Parses a Solomon-format instance. Throws std::runtime_error on malformed input.
[[nodiscard]] Instance read_solomon(std::istream& in, DistanceRounding rounding = DistanceRounding::kNone);

/// Reads a Solomon-format instance from a file. Throws std::runtime_error if the file cannot be read.
[[nodiscard]] Instance read_solomon_file(const std::filesystem::path& path,
                                         DistanceRounding rounding = DistanceRounding::kNone);

}  // namespace vrp
