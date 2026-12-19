#pragma once
#include "../shared/BlockParameterTypes.h"
#include "Limits.h"
namespace ava::modules::nst_drop {
using namespace ava::modules::chain::parameters;
inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::nstStrength, {"nst.strength", ParameterType::floating, float(::nst::minStrength), float(::nst::maxStrength), .0001f, .3f, "", 0, "", {.hostSlot = false}}, {"NST", "FORCE"}},
    {ParameterSlot::nstSteps, {"nst.steps", ParameterType::floating, 1, 16, 1, 8, "", 0, "", {.hostSlot = false}}, {"NST", "STEPS"}},
    {ParameterSlot::nstMode, {"nst.mode", ParameterType::choice, 0, 1, 1, 1, "", 2, "", {.hostSlot = false}}, {"NST", "MODE"}},
    {ParameterSlot::nstCfg, {"nst.cfg", ParameterType::floating, 0, 4, .05f, 1, "", 2, "", {.hostSlot = false}}, {"NST", "CFG"}},
    {ParameterSlot::nstApg, {"nst.apg", ParameterType::floating, 0, 1, .05f, 1, "", 2, "", {.hostSlot = false}}, {"NST", "APG"}},
    {ParameterSlot::nstSeedLeft, {"nst.seed-left", ParameterType::floating, 0, 99999, 1, 0, "", 0, "", {.hostSlot = false}}, {"NST", "SEED 1"}},
    {ParameterSlot::nstSeedRight, {"nst.seed-right", ParameterType::floating, 0, 99999, 1, 1, "", 0, "", {.hostSlot = false}}, {"NST", "SEED 2"}},
    {ParameterSlot::nstChunks, {"nst.chunks", ParameterType::choice, 0, 3, 1, 0, "", 2, "", {.hostSlot = false}}, {"NST", "CHUNKS"}},
    {ParameterSlot::nstSourceGain, {"nst.source-gain", ParameterType::floating, -48, 48, .1f, -6, "dB", 1, "", {.hostSlot = false}}, {"NST", "SOURCE GAIN"}},
    {ParameterSlot::nstBypass, {"nst.bypass", ParameterType::boolean, 0, 1, 1, 0, "", 2, "", {.hostSlot = false}}, {"NST", "BYPASS"}},
    {ParameterSlot::nstHidden, {"nst.hidden", ParameterType::boolean, 0, 1, 1, 0, "", 2, "", {.hostSlot = false}}, {"NST", "HIDDEN"}}
});
}
