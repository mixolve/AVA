#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"

namespace ava::modules::lcr {
using namespace ava::modules::chain::parameters;
inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    {ParameterSlot::lcrMethod, {"lcr.method", ParameterType::choice, 0, 1, 1, 0, ""}, {"LCR", "METHOD"}},
    {ParameterSlot::lcrWindow, {"lcr.window", ParameterType::choice, 0, 3, 1, 2, ""}, {"LCR", "WINDOW"}},
    {ParameterSlot::lcrOverlap, {"lcr.overlap", ParameterType::choice, 0, 2, 1, 1, ""}, {"LCR", "OVERLAP"}},
    {ParameterSlot::lcrSmooth, {"lcr.smooth", ParameterType::floating, 0.f, 500.f, 1.f, 50.f, "ms", 0}, {"LCR", "SMOOTH"}},
    {ParameterSlot::lcrMaskSmooth, {"lcr.mask-smooth", ParameterType::floating, 0.f, 500.f, 1.f, 20.f, "ms", 0}, {"LCR", "MASK SMOOTH"}},
    {ParameterSlot::lcrCenter, {"lcr.center", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "lcr.center.bypass", {"lcr.center.mute.icon", "MUTE", true}}, {"LCR", "CENTER"}},
    {ParameterSlot::lcrCenterBypass, {"lcr.center.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / CENTER", "BYPASS"}},
    {ParameterSlot::lcrCenterMute, {"lcr.center.mute.icon", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / CENTER", "MUTE"}},
    {ParameterSlot::lcrSides, {"lcr.sides", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "lcr.sides.bypass", {"lcr.sides.mute.icon", "MUTE", true}}, {"LCR", "SIDES"}},
    {ParameterSlot::lcrSidesBypass, {"lcr.sides.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / SIDES", "BYPASS"}},
    {ParameterSlot::lcrSidesMute, {"lcr.sides.mute.icon", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / SIDES", "MUTE"}},
    {ParameterSlot::lcrLeft, {"lcr.left", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "lcr.left.bypass", {"lcr.left.mute.icon", "MUTE", true}}, {"LCR", "LEFT"}},
    {ParameterSlot::lcrLeftMute, {"lcr.left.mute.icon", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / LEFT", "MUTE"}},
    {ParameterSlot::lcrLeftBypass, {"lcr.left.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / LEFT", "BYPASS"}},
    {ParameterSlot::lcrRight, {"lcr.right", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "lcr.right.bypass", {"lcr.right.mute.icon", "MUTE", true}}, {"LCR", "RIGHT"}},
    {ParameterSlot::lcrRightMute, {"lcr.right.mute.icon", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / RIGHT", "MUTE"}},
    {ParameterSlot::lcrRightBypass, {"lcr.right.bypass", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / RIGHT", "BYPASS"}},
});
}
