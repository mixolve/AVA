#pragma once
#include <array>

namespace ava::modules::rect {
struct Parameters {
    bool active = true;
    bool halfPositive=false,halfNegative=false,fullPositive=false,fullNegative=false;
};
}
