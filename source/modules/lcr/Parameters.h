#pragma once

namespace ava::modules::lcr {

struct Parameters {
    bool active = true;
    int method = 0;              // 0 CENTRE: common part is the centre. 1 PRIMARY: it keeps its place
    int window = 2;              // index into windowSizes
    int overlap = 1;             // index into overlaps
    float smoothMs = 50.0f;      // averaging of the channel statistics
    float maskSmoothMs = 20.0f;  // averaging of the separation gains
    float centerDb = 0.0f;
    bool centerMute = false;
    float sidesDb = 0.0f;        // what is left over on both sides
    bool sidesMute = false;
    float leftDb = 0.0f;         // added to sidesDb on the left
    float rightDb = 0.0f;        // and on the right
    bool leftMute = false;
    bool rightMute = false;
};

}
