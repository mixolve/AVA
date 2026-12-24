#pragma once

namespace ava::modules::mts {

// STATIC + LEVEL: two complementary combs.
struct CombParameters {
    bool active = true;
    int combCount = 0; // 0 is off
    bool combCountBypass = false;
    float combShift = 0.0f;
    bool combShiftBypass = false;
    float combMix = 100.0f;
    float protectHz = 0.0f; // below it the two channels stay equal
    float protectTopHz = 20000.0f; // and above it; 20 kHz is off
};

struct Parameters {
    bool active = true;
    int type = 0;           // 0 STATIC: regular comb. 1 RANDOM: random pattern
    int mode = 1;           // 0 PHASE: random phase shifts. 1 LEVEL: random left/right balance
    float widthHz = 200.0f; // LEVEL: width of a band that goes to one side
    float amount = 0.0f;    // 0..100 %: phase offsets up to +-180 degrees
    int seed = 1;           // which fixed pattern of offsets
    bool move = false;      // the pattern drifts at random; seed is not used
    float periodS = 100.0f;  // seconds for one swing of the drift, there and back
    int window = 1;         // index into windowSizes
    int overlap = 1;        // index into overlaps
    float protectHz = 0.0f; // nothing below this frequency is changed
    float protectTopHz = 20000.0f; // nor above this one; 20 kHz is off
};

}
