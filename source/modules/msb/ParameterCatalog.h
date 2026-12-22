#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::msb
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::mid, { "mid.balance", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "", 2, "" } , {"MSB", "MID"} },
    { ParameterSlot::side, { "side.balance", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "", 2, "" } , {"MSB", "SIDE"} },
});
}
