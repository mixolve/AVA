#pragma once
#include "../modules/shared/BlockCatalog.h"
#include "../modules/eql/Descriptor.h"
#include "../modules/dyn/Descriptor.h"
#include "ModuleStackCore.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <array>

namespace module_order
{
inline constexpr int eql = 12, dyn = 13, sibil = 14, sat = 15, nst = 16, declick = 17, ana = 18, lcr = 19, mts = 20;
// dyn is DYN-T.
inline constexpr int dynSpectral = ava::module_stack::copyOnlyType;
inline constexpr bool isDyn(int type) { return type == dyn || type == dynSpectral; }
inline constexpr int shear = 5, ortho = 7;
using Order = std::array<int, 13>;
inline constexpr Order defaultOrder {eql,0,1,2,3,4,5,6,7,8,10,11,dyn};
struct Description { int id; const char* name; };
// The type numbers are saved in projects.
inline constexpr std::array<int, ava::modules::chain::blocks::count> chainTypes {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 11, sibil, sat, nst, declick, lcr, mts };
inline constexpr int fromChain(int index) { return chainTypes[size_t(index)]; }
inline constexpr int chainIndex(int type)
{
    for (size_t index = 0; index < chainTypes.size(); ++index)
        if (chainTypes[index] == type) return int(index);
    return -1;
}
inline constexpr bool isChain(int type) { return chainIndex(type) >= 0; }
inline constexpr auto descriptions = []
{
    std::array<Description, chainTypes.size() + 4> result {{
        {eql, ava::modules::eql::displayName},
        {dyn, ava::modules::dyn::displayName},
        {ana, "ANA"},
        {dynSpectral, ava::modules::dyn::spectralDisplayName}
    }};
    for (size_t index = 0; index < chainTypes.size(); ++index)
        result[index + 4] = { chainTypes[index], ava::modules::chain::blocks::descriptions[index].name };
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    return result;
}();
inline constexpr const char* name(int type)
{
    for (const auto& description : descriptions)
        if (description.id == type) return description.name;
    return "";
}
// The module picker: fixed columns, top to bottom; -1 ends a column.
// ANA sits in the bottom cell of the first column, DECLICK in the last column.
inline constexpr std::array<std::array<int, 10>, 4> pickerColumns {{
    {eql, dyn, dynSpectral, sat, -1, -1, -1, -1, -1, -1},
    {0, 1, 4, 6, ortho, shear, 8, -1, -1, -1},   // LISTEN, GAINS, PAN, MSBAL, ORT, SHEAR, RECT
    {2, 3, lcr, sibil, 10, 11, -1, -1, -1, -1},  // DELAY, PHASE, LCR, SIBIL, FSHIFT, VSPEED
    {mts, nst, -1, -1, -1, -1, -1, -1, -1, -1}
}};
}
