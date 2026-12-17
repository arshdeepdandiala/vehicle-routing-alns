#pragma once

#include <sstream>
#include <string>

#include "vrp/instance.hpp"

namespace vrp::test {

/// A hand-built instance small enough to check by hand.
///
///   depot 0 at (0, 0), open [0, 100]
///   1 at (3, 0)   q=4  window [0, 10]    service 1
///   2 at (3, 4)   q=4  window [0, 20]    service 1
///   3 at (0, 4)   q=4  window [20, 30]   service 1
///   4 at (-6, 0)  q=6  window [0, 8]     service 0
///
/// Capacity 10, fleet 3. Arc lengths: c01 = 3, c12 = 4, c23 = 3, c30 = 4, c04 = 6.
/// Route 1-2-3: drive 3, serve 1 to t=4, drive 4 to t=8, serve to 9, drive 3 to t=12, wait to 20,
/// serve to 21, drive 4 home at t=25. Distance 14, load 12 (over capacity 10), wait 8.
inline constexpr const char* kTinyInstance = R"(TINY

VEHICLE
NUMBER     CAPACITY
  3          10

CUSTOMER
CUST NO.  XCOORD.   YCOORD.    DEMAND   READY TIME  DUE DATE   SERVICE   TIME

    0       0          0          0          0        100          0
    1       3          0          4          0         10          1
    2       3          4          4          0         20          1
    3       0          4          4         20         30          1
    4      -6          0          6          0          8          0
)";

inline Instance tiny_instance() {
    std::istringstream in(kTinyInstance);
    return read_solomon(in);
}

/// One of the Solomon files kept in tests/data (c101, r101, rc201).
inline Instance fixture(const std::string& name) {
    return read_solomon_file(std::string(VRP_TEST_DATA_DIR) + "/" + name + ".txt");
}

}  // namespace vrp::test
