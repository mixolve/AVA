#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::rect
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::halfPositive, { "hpos", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"RCT", "HALF POSITIVE"} },
    { ParameterSlot::halfNegative, { "hneg", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"RCT", "HALF NEGATIVE"} },
    { ParameterSlot::fullPositive, { "fpos", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"RCT", "FULL POSITIVE"} },
    { ParameterSlot::fullNegative, { "fneg", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"RCT", "FULL NEGATIVE"} },
    { ParameterSlot::rectBypass, { "rect.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"RCT", "BYPASS"} },
    { ParameterSlot::rectHidden, { "rect.hidden", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"RCT", "HIDDEN"} },
});
}
