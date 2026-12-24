#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"

namespace ava::modules::mts {
using namespace ava::modules::chain::parameters;
inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::combCount, {"comb.count", ParameterType::floating, 0, 100, 1, 0, "", 0, "comb.count.bypass"}, {"MTS", "BANDS"}},
    {ParameterSlot::combCountBypass, {"comb.count.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / BANDS", "BYPASS"}},
    {ParameterSlot::combShift, {"comb.shift", ParameterType::floating, -50, 50, 0.01f, 0, "", 0, "comb.shift.bypass"}, {"MTS", "SHIFT"}},
    {ParameterSlot::combShiftBypass, {"comb.shift.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / SHIFT", "BYPASS"}},
    {ParameterSlot::combMix, {"comb.mix", ParameterType::floating, 0, 100, 0.01f, 100, "%", 2, "comb.count.bypass"}, {"MTS", "MIX"}},
    {ParameterSlot::mtsSide, {"mts.side", ParameterType::floating, 0, 24, 0.01f, 0, "dB", 2, "mts.side.bypass"}, {"MTS", "BIAS"}},
    {ParameterSlot::mtsSideMid, {"mts.side-mid", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2}, {"MTS / BIAS", "MID"}},
    {ParameterSlot::mtsSideBalance, {"mts.side-balance", ParameterType::boolean, 0, 1, 1, 1, ""}, {"MTS / BIAS", "BALANCE"}},
    {ParameterSlot::mtsSideBypass, {"mts.side.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / BIAS", "BYPASS"}},
    {ParameterSlot::mtsAsym, {"mts.asym", ParameterType::floating, 0, 100, 0.01f, 0, "%", 2, "mts.asym.bypass"}, {"MTS", "ASYM"}},
    {ParameterSlot::mtsAsymBypass, {"mts.asym.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / ASYM", "BYPASS"}},
    {ParameterSlot::mtsAsymBalance, {"mts.asym-balance", ParameterType::boolean, 0, 1, 1, 1, ""}, {"MTS / ASYM", "BALANCE"}},
    {ParameterSlot::mtsAsymFloor, {"mts.asym-floor", ParameterType::floating, -120, 0, 0.01f, -80, "dB"}, {"MTS / ASYM", "FLOOR"}},
    {ParameterSlot::mtsOdd, {"mts.odd", ParameterType::floating, 0, 24, 0.01f, 0, "dB", 2, "mts.odd.bypass"}, {"MTS", "ODD"}},
    {ParameterSlot::mtsOddBypass, {"mts.odd.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / ODD", "BYPASS"}},
    {ParameterSlot::mtsOddTurn, {"mts.odd-turn", ParameterType::boolean, 0, 1, 1, 1, ""}, {"MTS / ODD", "90"}},
    {ParameterSlot::mtsOversample, {"mts.oversample", ParameterType::choice, 0, 4, 1, 0, "", 2, "mts.oversample.bypass"}, {"MTS", "OVERSMP"}},
    {ParameterSlot::mtsOversampleBypass, {"mts.oversample.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / OVERSMP", "BYPASS"}},
    {ParameterSlot::mtsType, {"mts.type", ParameterType::choice, 0, 1, 1, 0, ""}, {"MTS", "TYPE"}},
    {ParameterSlot::mtsHaasLeft, {"mts.haas-left", ParameterType::floating, -100.f, 100.f, 0.01f, 0.f, "ms", 2, "mts.haas-left.bypass"}, {"MTS", "HAAS LEFT"}},
    {ParameterSlot::mtsHaasRight, {"mts.haas-right", ParameterType::floating, -100.f, 100.f, 0.01f, 0.f, "ms", 2, "mts.haas-right.bypass"}, {"MTS", "HAAS RIGHT"}},
    {ParameterSlot::mtsHaasLeftBypass, {"mts.haas-left.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / HAAS LEFT", "BYPASS"}},
    {ParameterSlot::mtsHaasRightBypass, {"mts.haas-right.bypass", ParameterType::boolean, 0, 1, 1, 0, ""}, {"MTS / HAAS RIGHT", "BYPASS"}},
    {ParameterSlot::mtsMode, {"mts.mode", ParameterType::choice, 0, 1, 1, 1, ""}, {"MTS", "MODE"}},
    {ParameterSlot::mtsWidth, {"mts.width", ParameterType::floating, 1.f, 2000.f, 1.f, 200.f, "Hz", 0}, {"MTS", "WIDTH"}},
    {ParameterSlot::mtsAmount, {"mts.amount", ParameterType::floating, 0.f, 100.f, 0.01f, 0.f, "%", 2}, {"MTS", "AMOUNT"}},
    {ParameterSlot::mtsSeed, {"mts.seed", ParameterType::floating, 1.f, 999.f, 1.f, 1.f, "", 0}, {"MTS", "SEED"}},
    {ParameterSlot::mtsPeriod, {"mts.period", ParameterType::floating, 1.f, 12000.f, 1.f, 100.f, "s", 0, "", {"mts.move", "ON"}}, {"MTS", "MOVE TIME"}},
    {ParameterSlot::mtsMove, {"mts.move", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"MTS", "MOVE"}},
    {ParameterSlot::mtsWindow, {"mts.window", ParameterType::choice, 0, 4, 1, 1, ""}, {"MTS", "WINDOW"}},
    {ParameterSlot::mtsOverlap, {"mts.overlap", ParameterType::choice, 0, 2, 1, 1, ""}, {"MTS", "OVERLAP"}},
    {ParameterSlot::mtsProtectTop, {"mts.protect-top", ParameterType::floating, 200.f, 20000.f, 1.f, 20000.f, "Hz", 0}, {"MTS", "PROTECT TOP"}},
    {ParameterSlot::mtsProtect, {"mts.protect", ParameterType::floating, 0.f, 2000.f, 1.f, 0.f, "Hz", 0}, {"MTS", "PROTECT"}},
});
}
