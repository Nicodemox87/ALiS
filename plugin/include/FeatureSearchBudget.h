// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
namespace alis {
// Keep at least 3/4 of the worker ceiling for coordinates, output, octree,
// allocator overhead and other temporary data. Never truncate a neighbourhood.
inline std::uint64_t featureCandidateBudget(std::uint64_t bytes,int threads){
    const auto perThread=bytes/4/std::uint64_t(std::max(1,threads))/96;
    return std::max<std::uint64_t>(1,std::min<std::uint64_t>(2000000,perThread));
}
}
