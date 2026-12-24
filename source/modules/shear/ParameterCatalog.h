#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::shear
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::impact, { "impact", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "", 2, "impact.bypass" } , {"SHEAR", "IMPACT"} },
    { ParameterSlot::impactDirection, { "direction", ParameterType::choice, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"SHEAR", "DIRECT"} },
    { ParameterSlot::impactBypass, { "impact.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"SHEAR / IMPACT", "BYPASS"} },
});
}
