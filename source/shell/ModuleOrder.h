#pragma once
#include "../modules/shared/BlockCatalog.h"
#include "../modules/eql/Descriptor.h"
#include "../modules/dyn/Descriptor.h"
#include <juce_core/juce_core.h>
#include <array>

namespace module_bypass
{
struct Description { int id; const char* name; const char* bypassStateKey; };
inline constexpr std::array<Description, 3> descriptions {{{0,"CHAIN","ava.module_bypass.chain"},{1,"EQL","ava.module_bypass.eql"},{2,"DYN","ava.module_bypass.dyn"}}};
}
namespace module_order
{
inline constexpr int eql = 12, dyn = 13, sibil = 14, sat = 15, nst = 16, declick = 17, ana = 18;
inline constexpr int shear = 5, ortho = 7;
inline constexpr bool isChain(int type) { return (type >= 0 && type < eql) || type == sibil || type == sat || type == nst || type == declick; }
inline constexpr int chainIndex(int type) { return type >= sibil ? type - 2 : type; }
inline constexpr int fromChain(int index) { return index >= eql ? index + 2 : index; }
// Per-band EQL/DYN hidden bits represent DSP bypass, not MODULES visibility.
// New projects start unbypassed; saved project flags are still restored.
inline constexpr unsigned defaultBypassMask = 0u;
using Order = std::array<int, 14>;
inline constexpr Order defaultOrder {eql,0,1,2,3,4,5,6,7,8,9,10,11,dyn};
inline juce::String bandBypassKey(size_t rangeIndex, int moduleId)
{
    return "ava.block_hidden.band-" + juce::String(int(rangeIndex + 1))
        + (moduleId == eql ? ".eql" : ".dyn");
}
struct Description { int id; const char* name; };
inline constexpr std::array<Description, 19> descriptions {{
    {0, ava::modules::chain::blocks::descriptions[0].name},
    {1, ava::modules::chain::blocks::descriptions[1].name},
    {2, ava::modules::chain::blocks::descriptions[2].name},
    {3, ava::modules::chain::blocks::descriptions[3].name},
    {4, ava::modules::chain::blocks::descriptions[4].name},
    {5, ava::modules::chain::blocks::descriptions[5].name},
    {6, ava::modules::chain::blocks::descriptions[6].name},
    {7, ava::modules::chain::blocks::descriptions[7].name},
    {8, ava::modules::chain::blocks::descriptions[8].name},
    {9, ava::modules::chain::blocks::descriptions[9].name},
    {10, ava::modules::chain::blocks::descriptions[10].name},
    {11, ava::modules::chain::blocks::descriptions[11].name},
    {eql, ava::modules::eql::displayName},
    {dyn, ava::modules::dyn::displayName},
    {sibil, ava::modules::sibil::description.name},
    {sat, ava::modules::sat::description.name},
    {nst, ava::modules::nst_drop::description.name},
    {declick, ava::modules::declick::description.name},
    {ana, "ANA"}
}};
using CatalogOrder = std::array<int, descriptions.size()>;
// Each six entries form a separate two-column, three-row catalog tile.
inline constexpr CatalogOrder defaultCatalogOrder {
    0, 1, 4, 6, ortho, shear,  // Matrix: LSN, GN, PAN, MSB, ORT, SHR
    eql, dyn, sat, sibil, declick, ana,
    2, 3, 10, 11, 9, 8,
    nst
};
// Default catalog placement: four tiles of six cells (left column, then right), -1 is vacant.
inline constexpr int catalogColumns = 4;
inline constexpr std::array<int, catalogColumns * 6> defaultCatalogCells {
    eql, sat, -1,     dyn, -1, 9,             // ... CMB
    0, 4, 6,          1, ortho, shear,        // LSN, PAN, MSB / GN, ORT, SHR
    10, 2, sibil,     11, 3, 8,               // SFT, DL, SBL / VSD, PHS, RCT
    -1, -1, -1,       ana, nst, declick
};
}
