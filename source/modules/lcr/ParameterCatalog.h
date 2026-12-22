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
    {ParameterSlot::lcrCenter, {"lcr.center", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "", {"lcr.center.mute.icon", "MT", true}}, {"LCR", "CENTER"}},
    {ParameterSlot::lcrCenterMute, {"lcr.center.mute.icon", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / CENTER", "MUTE"}},
    {ParameterSlot::lcrSides, {"lcr.sides", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2, "", {"lcr.sides.mute.icon", "MT", true}}, {"LCR", "SIDES"}},
    {ParameterSlot::lcrSidesMute, {"lcr.sides.mute.icon", ParameterType::boolean, 0.f, 1.f, 1.f, 0.f, ""}, {"LCR / SIDES", "MUTE"}},
    {ParameterSlot::lcrLeft, {"lcr.left", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2}, {"LCR", "LEFT"}},
    {ParameterSlot::lcrRight, {"lcr.right", ParameterType::floating, float(ava::modules::dsp::gainMinimumDb), float(ava::modules::dsp::gainMaximumDb), 0.01f, 0.0f, "dB", 2}, {"LCR", "RIGHT"}},
});
}
