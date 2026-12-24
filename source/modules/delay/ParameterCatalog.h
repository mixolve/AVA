#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::delay
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::stereoDelay, { "stereo.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "stereo.delay.bypass" } , {"DELAY", "STEREO"} },
    {ParameterSlot::stereoDelayBypass, {"stereo.delay.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"DELAY / STEREO", "BYPASS"}},
    { ParameterSlot::leftDelay, { "left.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "left.delay.bypass" } , {"DELAY", "LEFT"} },
    {ParameterSlot::leftDelayBypass, {"left.delay.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"DELAY / LEFT", "BYPASS"}},
    { ParameterSlot::rightDelay, { "right.delay", ParameterType::floating, -100.0f, 100.0f, 0.01f, 0.0f, "ms", 2, "right.delay.bypass" } , {"DELAY", "RIGHT"} },
    {ParameterSlot::rightDelayBypass, {"right.delay.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"DELAY / RIGHT", "BYPASS"}},
});
}
