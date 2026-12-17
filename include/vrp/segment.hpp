#pragma once

#include <algorithm>
#include <cstddef>

#include "vrp/instance.hpp"

namespace vrp {

/// Time-warp tolerance inside the solvers. Tighter than the evaluator's kTimeTolerance, so anything a solver
/// accepts the evaluator accepts too.
inline constexpr double kSolverTolerance = 1e-7;

/// Summary of a sequence of visits, enough to check capacity and time windows of any concatenation in O(1).
///
/// This is the time-warp concatenation of Vidal, Crainic, Gendreau and Prins (2013), which generalises
/// Savelsbergh's forward/backward slack. For a sequence visited in order:
///   duration   minimum time from the start of service at the first node to the end of service at the last
///   time_warp  total lateness that cannot be avoided; the sequence is time-feasible iff time_warp == 0
///   earliest   earliest start of service at the first node that achieves that duration
///   latest     latest start of service at the first node that keeps time_warp at its minimum
/// A route is a segment from the depot back to the depot.
struct Segment {
    int first = 0;
    int last = 0;
    int load = 0;
    double distance = 0.0;
    double duration = 0.0;
    double time_warp = 0.0;
    double earliest = 0.0;
    double latest = 0.0;

    /// One node on its own: service time s_i, window [e_i, l_i].
    static Segment node(const Instance& inst, int i) {
        const auto k = static_cast<std::size_t>(i);
        return {i, i, inst.demand[k], 0.0, inst.service[k], 0.0, inst.ready[k], inst.due[k]};
    }

    /// Concatenation a ⊕ b, travelling from a.last to b.first.
    static Segment join(const Instance& inst, const Segment& a, const Segment& b) {
        const double travel = inst.travel_time(a.last, b.first);
        const double delta = a.duration - a.time_warp + travel;
        const double wait = std::max(b.earliest - delta - a.latest, 0.0);
        const double warp = std::max(a.earliest + delta - b.latest, 0.0);
        Segment s;
        s.first = a.first;
        s.last = b.last;
        s.load = a.load + b.load;
        s.distance = a.distance + inst.dist(a.last, b.first) + b.distance;
        s.duration = a.duration + b.duration + travel + wait;
        s.time_warp = a.time_warp + b.time_warp + warp;
        s.earliest = std::max(b.earliest - delta, a.earliest) - wait;
        s.latest = std::min(b.latest - delta, a.latest) + warp;
        return s;
    }

    template <typename... Rest>
    static Segment join(const Instance& inst, const Segment& a, const Segment& b, const Rest&... rest) {
        return join(inst, join(inst, a, b), rest...);
    }

    [[nodiscard]] bool feasible(const Instance& inst) const {
        return load <= inst.capacity && time_warp <= kSolverTolerance;
    }
};

}  // namespace vrp
