#pragma once
#include <array>

namespace ava::modules::delay {
struct Parameters {
    bool active = true;
    float stereoDelayMs=0.f,leftDelayMs=0.f,rightDelayMs=0.f;
};
}
