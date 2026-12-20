#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"

namespace ava::modules::sat
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::satInGain, {"sat.drive", ParameterType::floating, -48, 48, 0.01f, 0, "dB"}, {"SAT", "IN GAIN"}},
    {ParameterSlot::satEven, {"sat.even", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "sat.even.bypass"}, {"SAT", "EVEN"}},
    {ParameterSlot::satOdd, {"sat.odd", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "sat.odd.bypass"}, {"SAT", "ODD"}},
    {ParameterSlot::satH1, {"sat.h1", ParameterType::floating, harmonicOffDb, 0, 0.01f, 0, "dB", 2, "sat.h1.bypass", {.auxiliarySuffix = "sat.h1.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H1"}},
    {ParameterSlot::satH2, {"sat.h2", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h2.bypass", {.auxiliarySuffix = "sat.h2.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H2"}},
    {ParameterSlot::satH3, {"sat.h3", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h3.bypass", {.auxiliarySuffix = "sat.h3.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H3"}},
    {ParameterSlot::satH4, {"sat.h4", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h4.bypass", {.auxiliarySuffix = "sat.h4.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H4"}},
    {ParameterSlot::satH5, {"sat.h5", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h5.bypass", {.auxiliarySuffix = "sat.h5.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H5"}},
    {ParameterSlot::satH6, {"sat.h6", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h6.bypass", {.auxiliarySuffix = "sat.h6.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H6"}},
    {ParameterSlot::satH7, {"sat.h7", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h7.bypass", {.auxiliarySuffix = "sat.h7.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H7"}},
    {ParameterSlot::satH8, {"sat.h8", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h8.bypass", {.auxiliarySuffix = "sat.h8.phase", .auxiliaryLabel = "INV"}}, {"SAT", "H8"}},
    {ParameterSlot::satDynamics, {"sat.dynamics", ParameterType::floating, -100, 100, 0.01f, 0, "%", 2, "sat.dynamics.bypass"}, {"SAT", "IMPACT"}},
    {ParameterSlot::satDynamicsAttack, {"sat.dynamics-attack", ParameterType::floating, 0, 100, 0.01f, 0, "ms"}, {"SAT / IMPACT", "ATTACK"}},
    {ParameterSlot::satDynamicsRelease, {"sat.dynamics-release", ParameterType::floating, 1, 1000, 0.01f, 40, "ms"}, {"SAT / IMPACT", "RELEASE"}},
    {ParameterSlot::satDynamicsSensitivity, {"sat.dynamics-sensitivity", ParameterType::floating, -60, 0, 0.01f, -18.0f, "dB"}, {"SAT / IMPACT", "THRESH"}},
    {ParameterSlot::satDynamicsKnee, {"sat.dynamics-knee", ParameterType::floating, 0, 60, 0.01f, dynamicsKneeDefaultDb, "dB"}, {"SAT / IMPACT", "KNEE"}},
    {ParameterSlot::satMakeSideLr, {"sat.make-side-lr", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "sat.make-side-lr.bypass"}, {"SAT", "SIDE LR"}},
    {ParameterSlot::satSideLrBias, {"sat.side-lr-bias", ParameterType::floating, 0, 24, 0.01f, 12, "dB"}, {"SAT / SIDE LR", "BIAS"}},
    {ParameterSlot::satSideMsDrive, {"sat.side-ms-drive", ParameterType::floating, -48, 48, 0.01f, 0, "dB"}, {"SAT / SIDE MS", "IN GAIN"}},
    {ParameterSlot::satMakeSideMs, {"sat.make-side-ms", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "sat.make-side-ms.bypass"}, {"SAT", "SIDE MS"}},
    {ParameterSlot::satMix, {"sat.mix", ParameterType::floating, 0, 100, 0.01f, 100, "%", 2, "", {"sat.delta", "DELTA"}}, {"SAT", "MIX"}},
    {ParameterSlot::satOutput, {"sat.output", ParameterType::floating, -48, 48, 0.01f, 0, "dB", 2, "", {.auxiliarySuffix = "sat.ag", .auxiliaryLabel = "AG", .secondAuxiliarySuffix = "sat.dc", .secondAuxiliaryLabel = "DC"}}, {"SAT", "OUTPUT"}},
    {ParameterSlot::satOversample, {"sat.oversample", ParameterType::choice, 0, 4, 1, 0, "", 2, "sat.oversample.bypass"}, {"SAT", "OVERSMP"}},
    {ParameterSlot::satDelta, {"sat.delta", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "DELTA"}},
    {ParameterSlot::satDc, {"sat.dc", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "DC BLOCK"}},
    {ParameterSlot::satAutoGain, {"sat.ag", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "AUTO GAIN"}},
    {ParameterSlot::satBypass, {"sat.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "BYPASS"}},
    {ParameterSlot::satHidden, {"sat.hidden", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "HIDDEN"}},
    {ParameterSlot::satH1Phase, {"sat.h1.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H1", "INV"}},
    {ParameterSlot::satH2Phase, {"sat.h2.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H2", "INV"}},
    {ParameterSlot::satH3Phase, {"sat.h3.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H3", "INV"}},
    {ParameterSlot::satH4Phase, {"sat.h4.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H4", "INV"}},
    {ParameterSlot::satH5Phase, {"sat.h5.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H5", "INV"}},
    {ParameterSlot::satH6Phase, {"sat.h6.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H6", "INV"}},
    {ParameterSlot::satH7Phase, {"sat.h7.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H7", "INV"}},
    {ParameterSlot::satH8Phase, {"sat.h8.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H8", "INV"}},
    {ParameterSlot::satEvenBypass, {"sat.even.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / EVEN", "BYPASS"}},
    {ParameterSlot::satOddBypass, {"sat.odd.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / ODD", "BYPASS"}},
    {ParameterSlot::satMakeSideLrBypass, {"sat.make-side-lr.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / SIDE LR", "BYPASS"}},
    {ParameterSlot::satMakeSideMsBypass, {"sat.make-side-ms.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / SIDE MS", "BYPASS"}},
    {ParameterSlot::satDynamicsBypass, {"sat.dynamics.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / IMPACT", "BYPASS"}},
    {ParameterSlot::satOversampleBypass, {"sat.oversample.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / OVERSMP", "BYPASS"}},
    {ParameterSlot::satH1Bypass, {"sat.h1.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H1", "BYPASS"}},
    {ParameterSlot::satH2Bypass, {"sat.h2.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H2", "BYPASS"}},
    {ParameterSlot::satH3Bypass, {"sat.h3.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H3", "BYPASS"}},
    {ParameterSlot::satH4Bypass, {"sat.h4.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H4", "BYPASS"}},
    {ParameterSlot::satH5Bypass, {"sat.h5.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H5", "BYPASS"}},
    {ParameterSlot::satH6Bypass, {"sat.h6.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H6", "BYPASS"}},
    {ParameterSlot::satH7Bypass, {"sat.h7.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H7", "BYPASS"}},
    {ParameterSlot::satH8Bypass, {"sat.h8.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H8", "BYPASS"}}
});
}
