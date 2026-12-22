#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::delay
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::stereoDelay, { "stereo.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "" } , {"DL", "STEREO"} },
    { ParameterSlot::leftDelay, { "left.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "" } , {"DL", "LEFT"} },
    { ParameterSlot::rightDelay, { "right.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "" } , {"DL", "RIGHT"} },
});
}
