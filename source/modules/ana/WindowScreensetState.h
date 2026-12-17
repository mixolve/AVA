#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <optional>

namespace ava::modules::ana_module::window_screenset
{
// Private versioned, fixed-width little-endian payload for REAPER's opaque
// screenset data. No pointer, native struct padding or host endian dependency.
struct State
{
    int x = 0, y = 0, width = 0, height = 0;
    bool open = false, positioned = false;
};
inline constexpr int bytes = 24;
inline constexpr std::uint32_t magic = 0x31414e41; // ANA1
inline constexpr int getHwnd = 0, isDocked = 1, switchDock = 4;
inline constexpr int loadState = 0x100, saveState = 0x101, wantStateSize = 0x102;
inline void write32(unsigned char* p, std::uint32_t n)
{
    for (int i = 0; i < 4; ++i) p[i] = static_cast<unsigned char>(n >> (i * 8));
}
inline std::uint32_t read32(const unsigned char* p)
{
    std::uint32_t result = 0;
    for (int i = 0; i < 4; ++i) result |= std::uint32_t(p[i]) << (i * 8);
    return result;
}
inline int signedCoordinate(std::uint32_t value)
{
    return value <= 0x7fffffffU ? int(value) : int(std::int64_t(value) - 0x100000000LL);
}
// A registration-time replay or an absent record is not a user-requested
// change of screenset. Preserve the authoritative project WIND preference.
inline bool shouldApplyLoad(bool registering, const void* input, int length)
{
    return !registering && input != nullptr && length == bytes;
}
inline int encode(const State& s, void* output, int capacity)
{
    if (output == nullptr) return bytes;
    if (capacity < bytes) return 0;
    auto* p = static_cast<unsigned char*>(output);
    write32(p, magic);
    write32(p + 4, (s.open ? 1U : 0U) | (s.positioned ? 2U : 0U));
    write32(p + 8, std::uint32_t(s.x)); write32(p + 12, std::uint32_t(s.y));
    write32(p + 16, std::uint32_t(s.width)); write32(p + 20, std::uint32_t(s.height));
    return bytes;
}
inline std::optional<State> decode(const void* input, int length)
{
    if (input == nullptr || length != bytes) return std::nullopt;
    auto* p = static_cast<const unsigned char*>(input);
    if (read32(p) != magic) return std::nullopt;
    const auto flags = read32(p + 4);
    const auto x = signedCoordinate(read32(p + 8)), y = signedCoordinate(read32(p + 12));
    const auto w = read32(p + 16), h = read32(p + 20);
    if (flags > 3 || x < -1000000 || x > 1000000 || y < -1000000 || y > 1000000
        || w == 0 || h == 0 || w > 32768 || h > 32768) return std::nullopt;
    return State{x, y, int(w), int(h), (flags & 1) != 0, (flags & 2) != 0};
}
}
