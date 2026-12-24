#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"

namespace ava::modules::sat
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::satInGain, {"sat.drive", ParameterType::floating, -48, 48, 0.01f, 0, "dB", 2, "sat.drive.bypass"}, {"SAT", "IN GAIN"}},
    {ParameterSlot::satEven, {"sat.even", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "sat.even.bypass"}, {"SAT", "EVEN"}},
    {ParameterSlot::satOdd, {"sat.odd", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "sat.odd.bypass"}, {"SAT", "ODD"}},
    {ParameterSlot::satEvenSolo, {"sat.even-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / EVEN", "SOLO"}},
    {ParameterSlot::satOddSolo, {"sat.odd-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / ODD", "SOLO"}},
    {ParameterSlot::satH2Solo, {"sat.h2-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H2", "SOLO"}},
    {ParameterSlot::satH3Solo, {"sat.h3-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H3", "SOLO"}},
    {ParameterSlot::satH4Solo, {"sat.h4-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H4", "SOLO"}},
    {ParameterSlot::satH5Solo, {"sat.h5-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H5", "SOLO"}},
    {ParameterSlot::satH6Solo, {"sat.h6-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H6", "SOLO"}},
    {ParameterSlot::satH7Solo, {"sat.h7-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H7", "SOLO"}},
    {ParameterSlot::satH8Solo, {"sat.h8-solo", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H8", "SOLO"}},
    {ParameterSlot::satEvenCurve, {"sat.even-curve", ParameterType::floating, 0.1f, 0.99f, 0.01f, 0.8f, "", 2}, {"SAT / EVEN", "CURVE"}},
    {ParameterSlot::satOddCurve, {"sat.odd-curve", ParameterType::floating, 0.1f, 0.99f, 0.01f, 0.8f, "", 2}, {"SAT / ODD", "CURVE"}},
    {ParameterSlot::satH1, {"sat.h1", ParameterType::floating, harmonicOffDb, 0, 0.01f, 0, "dB", 2, "sat.h1.bypass", {.auxiliarySuffix = "sat.h1.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H1"}},
    {ParameterSlot::satH2, {"sat.h2", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h2.bypass", {.auxiliarySuffix = "sat.h2.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H2"}},
    {ParameterSlot::satH3, {"sat.h3", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h3.bypass", {.auxiliarySuffix = "sat.h3.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H3"}},
    {ParameterSlot::satH4, {"sat.h4", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h4.bypass", {.auxiliarySuffix = "sat.h4.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H4"}},
    {ParameterSlot::satH5, {"sat.h5", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h5.bypass", {.auxiliarySuffix = "sat.h5.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H5"}},
    {ParameterSlot::satH6, {"sat.h6", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h6.bypass", {.auxiliarySuffix = "sat.h6.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H6"}},
    {ParameterSlot::satH7, {"sat.h7", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h7.bypass", {.auxiliarySuffix = "sat.h7.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H7"}},
    {ParameterSlot::satH8, {"sat.h8", ParameterType::floating, harmonicOffDb, 0, 0.01f, harmonicOffDb, "dB", 2, "sat.h8.bypass", {.auxiliarySuffix = "sat.h8.phase", .auxiliaryLabel = "PH"}}, {"SAT", "H8"}},
    {ParameterSlot::satDynamics, {"sat.dynamics", ParameterType::floating, -100, 100, 0.01f, 0, "%", 2, "sat.dynamics.bypass"}, {"SAT", "IMPACT"}},
    {ParameterSlot::satDynamicsAttack, {"sat.dynamics-attack", ParameterType::floating, 0, 100, 0.01f, 0, "ms"}, {"SAT / IMPACT", "ATTACK"}},
    {ParameterSlot::satDynamicsRelease, {"sat.dynamics-release", ParameterType::floating, 1, 1000, 0.01f, 40, "ms"}, {"SAT / IMPACT", "RELEASE"}},
    {ParameterSlot::satDynamicsSensitivity, {"sat.dynamics-sensitivity", ParameterType::floating, -60, 0, 0.01f, -18.0f, "dB"}, {"SAT / IMPACT", "THRESH"}},
    {ParameterSlot::satDynamicsKnee, {"sat.dynamics-knee", ParameterType::floating, 0, 60, 0.01f, dynamicsKneeDefaultDb, "dB"}, {"SAT / IMPACT", "KNEE"}},
    {ParameterSlot::satMix, {"sat.mix", ParameterType::floating, 0, 100, 0.01f, 100, "%", 2, "sat.mix.bypass", {"sat.delta", "DELTA"}}, {"SAT", "MIX"}},
    {ParameterSlot::satOutput, {"sat.output", ParameterType::floating, -48, 48, 0.01f, 0, "dB", 2, "sat.output.bypass", {.auxiliarySuffix = "sat.ag", .auxiliaryLabel = "AG", .secondAuxiliarySuffix = "sat.dc", .secondAuxiliaryLabel = "DC"}}, {"SAT", "OUTPUT"}},
    {ParameterSlot::satOversample, {"sat.oversample", ParameterType::choice, 0, 4, 1, 0, "", 2, "sat.oversample.bypass"}, {"SAT", "OVERSMP"}},
    {ParameterSlot::satDelta, {"sat.delta", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "DELTA"}},
    {ParameterSlot::satDc, {"sat.dc", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "DC BLOCK"}},
    {ParameterSlot::satAutoGain, {"sat.ag", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT", "AUTO GAIN"}},
    {ParameterSlot::satH1Phase, {"sat.h1.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H1", "PH"}},
    {ParameterSlot::satH2Phase, {"sat.h2.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H2", "PH"}},
    {ParameterSlot::satH3Phase, {"sat.h3.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H3", "PH"}},
    {ParameterSlot::satH4Phase, {"sat.h4.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H4", "PH"}},
    {ParameterSlot::satH5Phase, {"sat.h5.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H5", "PH"}},
    {ParameterSlot::satH6Phase, {"sat.h6.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H6", "PH"}},
    {ParameterSlot::satH7Phase, {"sat.h7.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H7", "PH"}},
    {ParameterSlot::satH8Phase, {"sat.h8.phase", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H8", "PH"}},
    {ParameterSlot::satEvenBypass, {"sat.even.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / EVEN", "BYPASS"}},
    {ParameterSlot::satOddBypass, {"sat.odd.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / ODD", "BYPASS"}},
    {ParameterSlot::satDynamicsBypass, {"sat.dynamics.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / IMPACT", "BYPASS"}},
    {ParameterSlot::satOversampleBypass, {"sat.oversample.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / OVERSMP", "BYPASS"}},
    {ParameterSlot::satH1Bypass, {"sat.h1.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H1", "BYPASS"}},
    {ParameterSlot::satH2Bypass, {"sat.h2.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H2", "BYPASS"}},
    {ParameterSlot::satH3Bypass, {"sat.h3.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H3", "BYPASS"}},
    {ParameterSlot::satH4Bypass, {"sat.h4.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H4", "BYPASS"}},
    {ParameterSlot::satH5Bypass, {"sat.h5.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H5", "BYPASS"}},
    {ParameterSlot::satH6Bypass, {"sat.h6.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H6", "BYPASS"}},
    {ParameterSlot::satH7Bypass, {"sat.h7.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H7", "BYPASS"}},
    {ParameterSlot::satH8Bypass, {"sat.h8.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / H8", "BYPASS"}},
    {ParameterSlot::satInGainBypass, {"sat.drive.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / IN GAIN", "BYPASS"}},
    {ParameterSlot::satMixBypass, {"sat.mix.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / MIX", "BYPASS"}},
    {ParameterSlot::satOutputBypass, {"sat.output.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"SAT / OUTPUT", "BYPASS"}}
});
}
