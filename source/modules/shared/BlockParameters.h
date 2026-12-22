#pragma once

#include "BlockParameterTypes.h"
#include "../lsn/ParameterCatalog.h"
#include "../gn/ParameterCatalog.h"
#include "../dl/ParameterCatalog.h"
#include "../phs/ParameterCatalog.h"
#include "../pan/ParameterCatalog.h"
#include "../shr/ParameterCatalog.h"
#include "../msb/ParameterCatalog.h"
#include "../ort/ParameterCatalog.h"
#include "../rct/ParameterCatalog.h"
#include "../cmb/ParameterCatalog.h"
#include "../sft/ParameterCatalog.h"
#include "../vsd/ParameterCatalog.h"
#include "../sbl/ParameterCatalog.h"
#include "../sat/ParameterCatalog.h"
#include "../nst/ParameterCatalog.h"
#include "../dcl/ParameterCatalog.h"
#include "../lcr/ParameterCatalog.h"
#include "../mts/ParameterCatalog.h"

namespace ava::modules::chain::parameters
{
// The enum defines registration order; each module owns its parameter metadata.
inline constexpr auto parameterCatalog = []
{
    std::array<SlotDefinition, numParameterSlots> result {};
    std::array<int, numParameterSlots> uses {};
    const auto assign = [&] (const auto& catalog)
    {
        for (const auto& entry : catalog)
        {
            const auto index = toIndex(entry.slot);
            result[index] = entry;
            ++uses[index];
        }
    };
    assign(ava::modules::listen::parameterCatalog);
    assign(ava::modules::gain::parameterCatalog);
    assign(ava::modules::delay::parameterCatalog);
    assign(ava::modules::phase::parameterCatalog);
    assign(ava::modules::panorama::parameterCatalog);
    assign(ava::modules::shear::parameterCatalog);
    assign(ava::modules::msb::parameterCatalog);
    assign(ava::modules::ortho::parameterCatalog);
    assign(ava::modules::rect::parameterCatalog);
    assign(ava::modules::comb::parameterCatalog);
    assign(ava::modules::shift::parameterCatalog);
    assign(ava::modules::varispeed::parameterCatalog);
    assign(ava::modules::sibil::parameterCatalog);
    assign(ava::modules::sat::parameterCatalog);
    assign(ava::modules::nst_drop::parameterCatalog);
    assign(ava::modules::declick::parameterCatalog);
    assign(ava::modules::lcr::parameterCatalog);
    assign(ava::modules::mts::parameterCatalog);
    for (const auto count : uses)
        if (count != 1) throw "Every parameter slot must have exactly one owning block";
    return result;
}();

inline constexpr auto parameterSpecs = []
{
    std::array<ParameterSpec, numParameterSlots> result {};
    for (size_t index = 0; index < result.size(); ++index)
        result[index] = parameterCatalog[index].spec;
    return result;
}();

inline constexpr auto hostLabels = []
{
    std::array<HostLabel, numParameterSlots> result {};
    for (size_t index = 0; index < result.size(); ++index)
        result[index] = parameterCatalog[index].hostLabel;
    return result;
}();

inline constexpr std::array gainBypassSlots { ParameterSlot::gainStereoBypass, ParameterSlot::gainLeftBypass, ParameterSlot::gainRightBypass, ParameterSlot::gainMidBypass, ParameterSlot::gainSideBypass };

inline constexpr std::array listenExclusiveSlots { ParameterSlot::listenLc, ParameterSlot::listenRc,
    ParameterSlot::listenMc, ParameterSlot::listenSc, ParameterSlot::listenLl, ParameterSlot::listenRr, ParameterSlot::listenSs };
inline constexpr std::array rectExclusiveSlots { ParameterSlot::halfPositive, ParameterSlot::halfNegative,
    ParameterSlot::fullPositive, ParameterSlot::fullNegative };

ControlPolicy getControlPolicy(const juce::AudioProcessorValueTreeState& state, size_t range, const juce::String& suffix);

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
}
