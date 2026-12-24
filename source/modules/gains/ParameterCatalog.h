#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::gain
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::gainMid, { "mid.gain", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "mid.gain.bypass", { "mid.mute.icon", "MUTE", true } } , {"GAINS", "MID"} },
    { ParameterSlot::gainMidMute, { "mid.mute.icon", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / MID", "MUTE"} },
    { ParameterSlot::gainSide, { "side.gain", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "side.gain.bypass", { "side.mute.icon", "MUTE", true } } , {"GAINS", "SIDE"} },
    { ParameterSlot::gainSideMute, { "side.mute.icon", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / SIDE", "MUTE"} },
    { ParameterSlot::gainL, { "left.gain", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "left.gain.bypass", { "left.mute.icon", "MUTE", true } } , {"GAINS", "LEFT"} },
    { ParameterSlot::gainLMute, { "left.mute.icon", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / LEFT", "MUTE"} },
    { ParameterSlot::gainR, { "right.gain", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "right.gain.bypass", { "right.mute.icon", "MUTE", true } } , {"GAINS", "RIGHT"} },
    { ParameterSlot::gainRMute, { "right.mute.icon", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / RIGHT", "MUTE"} },
    { ParameterSlot::gainLr, { "stereo.gain", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "stereo.gain.bypass", { "stereo.mute.icon", "MUTE", true } } , {"GAINS", "STEREO"} },
    { ParameterSlot::gainLrMute, { "stereo.mute.icon", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / STEREO", "MUTE"} },
    { ParameterSlot::gainStereoBypass, { "stereo.gain.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / STEREO", "BYPASS"} },
    { ParameterSlot::gainLeftBypass, { "left.gain.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / LEFT", "BYPASS"} },
    { ParameterSlot::gainRightBypass, { "right.gain.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / RIGHT", "BYPASS"} },
    { ParameterSlot::gainMidBypass, { "mid.gain.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / MID", "BYPASS"} },
    { ParameterSlot::gainSideBypass, { "side.gain.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"GAINS / SIDE", "BYPASS"} },
});
}
