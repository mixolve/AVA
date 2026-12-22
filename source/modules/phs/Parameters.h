#pragma once
#include <array>

namespace ava::modules::phase {
struct Parameters {
    bool active = true;
    float stereoPhase=0.f,leftPhase=0.f,rightPhase=0.f;
};
}
