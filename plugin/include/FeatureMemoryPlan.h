// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include "BlockPerformance.h"
#include <cstdint>
#include <limits>
namespace alis {
// Resident destination fields and an optional clone compete with the worker.
// Plan against remaining physical RAM, never the machine's installed capacity.
inline std::uint64_t featureResidentBytes(std::uint64_t points,std::uint64_t fields){
    const auto maximum=std::numeric_limits<std::uint64_t>::max();
    if(fields>maximum/4 || (fields&&points>maximum/(fields*4)))return maximum;
    return points*fields*4;
}
inline std::uint64_t featureRemainingRam(std::uint64_t available,std::uint64_t fields,std::uint64_t copy){
    return fields>=available||copy>=available-fields?0:available-fields-copy;
}
inline std::uint64_t featureWorkerBudget(std::uint64_t available,std::uint64_t fields,std::uint64_t copy,bool automatic,std::uint64_t requested){
    const auto remaining=featureRemainingRam(available,fields,copy);
    return automatic?automaticWorkerBudget(remaining):boundedManualWorkerBudget(remaining,requested);
}
}
