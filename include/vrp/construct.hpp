#pragma once

#include <vector>

#include "vrp/instance.hpp"
#include "vrp/solution.hpp"

namespace vrp {

/// Parallel Clarke and Wright (1964) savings, checking capacity and time windows on every merge.
/// This is the "dispatcher rule" baseline. Routes are never reversed, since time windows make direction matter.
[[nodiscard]] Solution savings(const Instance& instance);

/// How Solomon's I1 picks the first customer of each new route.
enum class SeedRule { kFarthest, kEarliestDue };

/// Parameters of Solomon's (1987) I1 insertion heuristic.
///   c11 = d(i,u) + d(u,j) - mu * d(i,j)       extra distance of inserting u between i and j
///   c12 = b_j(new) - b_j                         how much later service at j starts
///   c1  = alpha1 * c11 + alpha2 * c12             best insertion place for u minimises c1
///   c2  = lambda * d(0,u) - c1                    the customer inserted next maximises c2
struct I1Params {
    double mu = 1.0;
    double lambda = 1.0;
    double alpha1 = 1.0;  // alpha2 = 1 - alpha1
    SeedRule seed = SeedRule::kFarthest;
};

/// Solomon's I1 sequential insertion with one parameter set.
[[nodiscard]] Solution solomon_i1(const Instance& instance, const I1Params& params);

/// The parameter sets tried by solomon_i1_best: Solomon's four (mu, lambda, alpha1) combinations,
/// (1,1,1), (1,2,1), (1,1,0), (1,2,0), each with both seed rules.
[[nodiscard]] std::vector<I1Params> i1_parameter_grid();

/// Runs I1 for every parameter set in i1_parameter_grid() and keeps the best by the hierarchical objective.
[[nodiscard]] Solution solomon_i1_best(const Instance& instance);

}  // namespace vrp
