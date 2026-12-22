#pragma once
#include <array>

namespace ava::modules::panorama {
struct Parameters {
    bool active = true;
    float left=-100.f,right=100.f,law=0.f;
};
}
