#pragma once

#include "../shared/BlockParameterTypes.h"

namespace ava::modules::listen
{
using ava::modules::chain::parameters::ParameterSlot;
using ava::modules::chain::parameters::ParameterType;
using ava::modules::chain::parameters::SlotDefinition;

inline constexpr auto parameterCatalog = std::to_array<SlotDefinition>({
    { ParameterSlot::listenLc, { "lc", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "LEFT CENTER"} },
    { ParameterSlot::listenRc, { "rc", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "RIGHT CENTER"} },
    { ParameterSlot::listenMc, { "mc", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "MID CENTER"} },
    { ParameterSlot::listenSc, { "sc", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "SIDE CENTER"} },
    { ParameterSlot::listenLl, { "ll", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "LEFT LEFT"} },
    { ParameterSlot::listenRr, { "rr", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "RIGHT RIGHT"} },
    { ParameterSlot::listenMsPlus3, { "ms+3", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "MS+3"} },
    { ParameterSlot::listenSs, { "ss", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "SIDE SIDE"} },
    { ParameterSlot::listenBypass, { "listen.bypass", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "BYPASS"} },
    { ParameterSlot::listenHidden, { "listen.hidden", ParameterType::boolean, 0.0f, 1.0f, 1.0f, 0.0f, "" } , {"LSN", "HIDDEN"} },
});
}
