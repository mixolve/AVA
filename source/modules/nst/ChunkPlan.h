#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nst::native
{
inline constexpr int modelSampleRate = 44100;
inline constexpr int samplesPerLatent = 4096;

struct RenderChunk
{
    int start, end;
    int length() const noexcept { return end - start; }
};

inline std::vector<RenderChunk> planChunks(int total, int requestedCount)
{
    const auto count = std::min(requestedCount, total);
    // Keep overlap short enough for each sample to belong to at most two chunks.
    const auto overlap = std::min(modelSampleRate, (total / count) / 2);
    const auto boundary = [total, count] (int index)
    {
        return static_cast<int>(static_cast<std::int64_t>(total) * index / count);
    };

    std::vector<RenderChunk> chunks;
    chunks.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index)
        chunks.push_back({
            boundary(index) - (index == 0 ? 0 : overlap / 2),
            boundary(index + 1) + (index + 1 == count ? 0 : overlap - overlap / 2)
        });
    return chunks;
}
}
