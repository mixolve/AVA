#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::delay
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::stereoDelay, { "stereo.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "delay.bypass" } , {"DL", "STEREO"} },
    { ParameterSlot::leftDelay, { "left.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "delay.bypass" } , {"DL", "LEFT"} },
    { ParameterSlot::rightDelay, { "right.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "delay.bypass" } , {"DL", "RIGHT"} },
    { ParameterSlot::delayBypass, { "delay.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"DL", "BYPASS"} },
    { ParameterSlot::delayHidden, { "delay.hidden", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"DL", "HIDDEN"} },
    { ParameterSlot::delayLinkOpp, { "delay.link.opp", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "", 0, "delay.bypass" } , {"DL", "LINK OPPOSITE"} },
});
}
