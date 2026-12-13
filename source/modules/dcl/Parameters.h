#pragma once

namespace ava::modules::declick {

// The user-facing repair width is expressed in milliseconds. The processor
// converts it to a bounded number of samples for the current sample rate.
struct Parameters {
    bool hidden = false;
    bool bypassed = false;
    float sensitivity = 65.0f;      // 0.01..100.00: higher detects quieter impulses
    float maxWidthMs = 1.0f;      // 0.01..5.00 ms
    bool delta = false;             // removed component only
};

}
