#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"

namespace ava::modules::sat
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::satDrive, {"sat.drive", ParameterType::floating, 0, 48, 0.01f, 0, "dB"}, {"SAT", "DRIVE"}},
    {ParameterSlot::satEven, {"sat.even", ParameterType::floating, 0, 100, 0.01f, 100, "%"}, {"SAT", "EVEN"}},
    {ParameterSlot::satOdd, {"sat.odd", ParameterType::floating, 0, 100, 0.01f, 100, "%"}, {"SAT", "ODD"}},
    {ParameterSlot::satH2, {"sat.h2", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB"}, {"SAT", "H2"}},
    {ParameterSlot::satH3, {"sat.h3", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB"}, {"SAT", "H3"}},
    {ParameterSlot::satH4, {"sat.h4", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB"}, {"SAT", "H4"}},
    {ParameterSlot::satH5, {"sat.h5", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB"}, {"SAT", "H5"}},
    {ParameterSlot::satDynamics, {"sat.dynamics", ParameterType::floating, -100, 100, 0.01f, 0, "%"}, {"SAT", "DYNAMICS"}},
    {ParameterSlot::satMakeSideLr, {"sat.make-side-lr", ParameterType::floating, 0, 100, 0.01f, 0, "%"}, {"SAT", "MAKE SIDE LR"}},
    {ParameterSlot::satMakeSide, {"sat.make-side", ParameterType::floating, 0, 100, 0.01f, 0, "%"}, {"SAT", "MAKE SIDE"}},
    {ParameterSlot::satMix, {"sat.mix", ParameterType::floating, 0, 100, 0.01f, 100, "%", 2, "", {"sat.delta", "DT"}}, {"SAT", "MIX"}},
    {ParameterSlot::satOutput, {"sat.output", ParameterType::floating, -48, 48, 0.01f, 0, "dB", 2, "", {.auxiliarySuffix = "sat.ag", .auxiliaryLabel = "AG", .secondAuxiliarySuffix = "sat.dc", .secondAuxiliaryLabel = "DC"}}, {"SAT", "OUTPUT"}},
    {ParameterSlot::satOversample, {"sat.oversample", ParameterType::choice, 0, 4, 1, 0, ""}, {"SAT", "OVERSAMPLE"}},
    {ParameterSlot::satDelta, {"sat.delta", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "DELTA"}},
    {ParameterSlot::satDc, {"sat.dc", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "DC BLOCK"}},
    {ParameterSlot::satAutoGain, {"sat.ag", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "AUTO GAIN"}},
    {ParameterSlot::satBypass, {"sat.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "BYPASS"}},
    {ParameterSlot::satHidden, {"sat.hidden", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "HIDDEN"}}
});
}
