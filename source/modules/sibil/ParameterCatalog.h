#pragma once
#include "Parameters.h"
#include "../shared/BlockParameterTypes.h"
namespace ava::modules::sibil {
using namespace ava::modules::chain::parameters;
inline constexpr auto parameterCatalog=std::to_array<SlotDefinition>({
    {ParameterSlot::sibilDetectorLevel, {"sibil.level",ParameterType::floating,-96.0f,0.0f,0.01f,-50.0f,"dB",2}, {"SIBIL","DET-LVL"}},
    {ParameterSlot::sibilSensitivity, {"sibil.brightness",ParameterType::floating,0.0f,100.0f,0.01f,50.0f,"",2}, {"SIBIL","SENS"}},
    {ParameterSlot::sibilNoise, {"sibil.noise",ParameterType::floating,0.0f,100.0f,0.01f,20.0f,"",2}, {"SIBIL","NOISINESS DETECT"}},
    {ParameterSlot::sibilFade, {"sibil.fade",ParameterType::floating,0.0f,100.0f,0.01f,defaultFadeMs,"ms",2}, {"SIBIL","X-FADE"}},
    {ParameterSlot::sibilGainS, {"sibil.gain-s",ParameterType::floating,-48.0f,48.0f,0.01f,0.0f,"dB",2,"",{"sibil.solo-s","SOLO",false}}, {"SIBIL","SIB"}},
    {ParameterSlot::sibilGainTonal, {"sibil.gain-rest",ParameterType::floating,-48.0f,48.0f,0.01f,0.0f,"dB",2,"",{"sibil.solo-rest","SOLO",false}}, {"SIBIL","TONAL"}},
    {ParameterSlot::sibilSoloS, {"sibil.solo-s",ParameterType::boolean,0.f,1.f,1.f,0.f,""}, {"SIBIL","SOLO-S"}},
    {ParameterSlot::sibilSoloTonal, {"sibil.solo-rest",ParameterType::boolean,0.f,1.f,1.f,0.f,""}, {"SIBIL","TONAL-S"}},
    {ParameterSlot::sibilLookahead, {lookaheadId, ParameterType::floating, 0.f, maximumLookaheadMs, 0.01f, defaultLookaheadMs, "ms", 2}, {"SIBIL","LA"}},
    {ParameterSlot::sibilHold, {holdId, ParameterType::floating, 0.f, maximumHoldMs, 0.01f, defaultHoldMs, "ms", 2}, {"SIBIL","HOLD"}},
});
}
