#pragma once
#include <array>
#include "Engine.h"

namespace ava::modules::shift {
struct Parameters {
    bool active = true;
    float shiftPitch=0.f,shiftFrequency=1000.f;ava::modules::chain::dsp::ShiftEngine::Options shiftOptions;
};
}
