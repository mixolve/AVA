#pragma once
#include <array>
#include "Engine.h"

namespace ava::modules::varispeed {
struct Parameters {
    bool active = true;
    ava::modules::chain::dsp::VarispeedEngine::Parameters varispeed;
};
}
