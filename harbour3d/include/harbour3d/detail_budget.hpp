#pragma once
#include <cstddef>

namespace harbour3d {
// One state per optional draw group. Leave more space when reintroducing
// a hidden group than when keeping one already visible. Units are bytes.
struct DetailBudget {
    bool omitted=false;
    constexpr bool fits(std::size_t available,std::size_t estimate,std::size_t hysteresis) {
        omitted=available<estimate || (omitted && available-estimate<hysteresis);
        return !omitted;
    }
};
} // namespace harbour3d
