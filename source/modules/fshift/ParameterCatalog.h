#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::shift
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::shiftPitch, { "shift.pitch", ParameterType::floating, -24.0f, 24.0f, 0.01f, 0.0f, "st", 2, "shift.pitch.bypass" } , {"FSHIFT", "PITCH"} },
    { ParameterSlot::shiftFrequency, { "shift.freq", ParameterType::floating, 20.0f, 20000.0f, 0.01f, 1000.0f, "Hz", 1 } , {"FSHIFT", "FREQ"} },
    { ParameterSlot::shiftWindow, { "shift.window", ParameterType::choice, 0.0f, 2.0f, 1.0f, 1.0f, "" } , {"FSHIFT", "WINDOW"} },
    { ParameterSlot::shiftPitchMode, { "shift.pitch-mode", ParameterType::choice, 0.0f, 2.0f, 1.0f, 2.0f, "" } , {"FSHIFT", "PITCH MODE"} },
    { ParameterSlot::shiftDetector, { "shift.detector", ParameterType::choice, 0.0f, 2.0f, 1.0f, 0.0f, "" } , {"FSHIFT", "DETECTOR"} },
    { ParameterSlot::shiftTransients, { "shift.transients", ParameterType::choice, 0.0f, 2.0f, 1.0f, 0.0f, "" } , {"FSHIFT", "TRANSIENTS"} },
    { ParameterSlot::shiftIndependentPhase, { "shift.independent-phase", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"FSHIFT", "IND-PH"} },
    { ParameterSlot::shiftOrder, { "shift.order", ParameterType::choice, 0.0f, 4.0f, 1.0f, 0.0f, "" } , {"FSHIFT", "ORDER"} },
    { ParameterSlot::shiftQ, { "shift.q", ParameterType::floating, -1.0f, 1.0f, 0.01f, 0.0f, "", 2, "shift.q.bypass" } , {"FSHIFT", "Q"} },
    { ParameterSlot::shiftGainOrig, { "shift.gain-orig", ParameterType::floating, -96.0f, 96.0f, 0.01f, 0.0f, "dB", 2, "shift.gain-orig.bypass", {"shift.solo-orig", "SOLO", false} } , {"FSHIFT", "ORIG"} },
    { ParameterSlot::shiftGainPitched, { "shift.gain-pitched", ParameterType::floating, -96.0f, 96.0f, 0.01f, 0.0f, "dB", 2, "shift.gain-pitched.bypass", {"shift.solo-pitched", "SOLO", false} } , {"FSHIFT", "PITCHED"} },
    { ParameterSlot::shiftSoloOrig, { "shift.solo-orig", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"FSHIFT", "ORIG-S"} },
    { ParameterSlot::shiftSoloPitched, { "shift.solo-pitched", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"FSHIFT", "PITCH-S"} },
    { ParameterSlot::shiftGainOrigBypass, { "shift.gain-orig.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"FSHIFT / ORIG", "BYPASS"} },
    { ParameterSlot::shiftPitchBypass, { "shift.pitch.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"FSHIFT / PITCH", "BYPASS"} },
    { ParameterSlot::shiftQBypass, { "shift.q.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"FSHIFT / Q", "BYPASS"} },
    { ParameterSlot::shiftGainPitchedBypass, { "shift.gain-pitched.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" }, {"FSHIFT / PITCHED", "BYPASS"} },
});
}
