#pragma once
#include <array>

namespace ava::modules::comb {
struct Parameters {
    bool active = true;
    bool combCountBypass=false,combShiftBypass=false;int combCount=0;float combShift=0.f,combMix=100.f;
    float protectHz=0.f; // below it the two channels stay equal (MTS)
    float protectTopHz=20000.f; // and above it; 20 kHz is off
};
}
