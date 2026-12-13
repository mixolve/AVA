#pragma once
#include <cstddef>

namespace ava::modules::chain::blocks
{
enum class Id : unsigned char { listen, gain, delay, phase, panorama, shear, balance, ortho, rect, comb, shift, varispeed, sibil, sat, nst, declick };
inline constexpr size_t count = 16;
struct Description
{
    Id id;
    const char* name;
    const char* bypassSuffix;
    const char* hiddenSuffix;
};
}
