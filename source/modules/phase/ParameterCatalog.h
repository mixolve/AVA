#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::phase
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::stereoPhase, { "stereo.phase", ParameterType::floating, -180.0f, 180.0f, 0.01f, 0.0f, "deg", 2, "stereo.phase.bypass" } , {"PHASE", "STEREO"} },
    {ParameterSlot::stereoPhaseBypass, {"stereo.phase.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"PHASE / STEREO", "BYPASS"}},
    { ParameterSlot::leftPhase, { "left.phase", ParameterType::floating, -180.0f, 180.0f, 0.01f, 0.0f, "deg", 2, "left.phase.bypass" } , {"PHASE", "LEFT"} },
    {ParameterSlot::leftPhaseBypass, {"left.phase.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"PHASE / LEFT", "BYPASS"}},
    { ParameterSlot::rightPhase, { "right.phase", ParameterType::floating, -180.0f, 180.0f, 0.01f, 0.0f, "deg", 2, "right.phase.bypass" } , {"PHASE", "RIGHT"} },
    {ParameterSlot::rightPhaseBypass, {"right.phase.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"PHASE / RIGHT", "BYPASS"}},
});
}
