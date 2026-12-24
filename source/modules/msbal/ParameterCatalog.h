#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::msbal
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::mid, { "mid.balance", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "", 2, "mid.balance.bypass" } , {"MSBAL", "MID"} },
    { ParameterSlot::side, { "side.balance", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "", 2, "side.balance.bypass" } , {"MSBAL", "SIDE"} },
    { ParameterSlot::midBypass, { "mid.balance.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"MSBAL / MID", "BYPASS"} },
    { ParameterSlot::sideBypass, { "side.balance.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"MSBAL / SIDE", "BYPASS"} },
});
}
