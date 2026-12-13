#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"

namespace ava::modules::declick {
using namespace ava::modules::chain::parameters;
inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::dclSensitivity, {"dcl.sensitivity", ParameterType::floating, 0.01f, 100.f, 0.01f, 65.f, "%", 2, "", {.auxiliarySuffix = "dcl.delta", .auxiliaryLabel = "DT"}}, {"DCL", "SENSITIVITY"}},
    {ParameterSlot::dclMaxWidth, {"dcl.width", ParameterType::floating, 0.01f, 5.0f, 0.01f, 1.0f, "ms", 2}, {"DCL", "MAX WIDTH"}},
    {ParameterSlot::dclDelta, {"dcl.delta", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"DCL", "DELTA"}},
    {ParameterSlot::dclBypass, {"dcl.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"DCL", "BYPASS"}},
    {ParameterSlot::dclHidden, {"dcl.hidden", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"DCL", "HIDDEN"}},
});
}
