#pragma once

// Real-time-safe, allocation-free scheduling estimates shared by Routing and
// Crossover. Only the caller of a synchronous batch updates the estimates;
// workers write their individual completion times into separate slots.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ava::routing
{
inline uint64_t schedulerNowNs() noexcept
{
    return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

struct WorkloadEstimate
{
    double nanosecondsPerSample = 0.0;
    uint16_t observations = 0;

    bool ready() const noexcept { return observations >= 2; }

    double cost(const int sampleCount) const noexcept
    {
        return nanosecondsPerSample * static_cast<double>(sampleCount);
    }

    void observe(const uint64_t elapsedNs, const int sampleCount) noexcept
    {
        if (sampleCount <= 0) return;
        const auto measured = static_cast<double>(elapsedNs) / sampleCount;
        if (observations == 0)
            nanosecondsPerSample = measured;
        else
            nanosecondsPerSample += (measured - nanosecondsPerSample)
                                    * (observations < 6 ? 0.25 : 0.125);
        if (observations != UINT16_MAX) ++observations;
    }
};

inline constexpr uint32_t maximumScheduledWorkers = 8;

// A planner is owned by one serial/parallel group, or by a single crossover.
// The plan does not mutate the processing order, just the execution order.
struct AdaptiveWorkload
{
    double estimatedHostOverheadNs = 18000.0;
    double estimatedLocalOverheadNs = 36000.0;
    uint8_t hostCooldown = 0;
    uint8_t localCooldown = 0;

    template <size_t Capacity>
    uint32_t plan(const std::array<WorkloadEstimate, Capacity>& history,
                  const std::array<uint32_t, Capacity>& keys,
                  std::array<uint32_t, Capacity>& order,
                  const uint32_t count, const int sampleCount,
                  const uint32_t maximumWorkers, const bool hostPool) noexcept
    {
        if (count < 2 || count > Capacity || maximumWorkers < 2) return 0;
        auto& cooldown = hostPool ? hostCooldown : localCooldown;
        if (cooldown > 0) { --cooldown; return 0; }

        double total = 0.0;
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto key = keys[i];
            if (key >= Capacity || !history[key].ready()) return 0;
            order[i] = i;
            total += history[key].cost(sampleCount);
        }
        // Sorting costs O(n log n) with no allocation. Heaviest tasks are
        // claimed first, so a worker finishing early steals the next task.
        std::sort(order.begin(), order.begin() + count, [&] (uint32_t a, uint32_t b)
        {
            return history[keys[a]].cost(sampleCount) > history[keys[b]].cost(sampleCount);
        });

        const auto maxW = std::min({maximumWorkers, count, maximumScheduledWorkers});
        const auto overhead = hostPool ? estimatedHostOverheadNs : estimatedLocalOverheadNs;
        if (total < overhead * 2.0) return 0;
        uint32_t selected = 0;
        double best = total;
        // Predict the critical path with greedy longest-processing-time-first
        // assignment and choose the number of workers, not one task/worker.
        for (uint32_t workers = 2; workers <= maxW; ++workers)
        {
            std::array<double, maximumScheduledWorkers> loads {};
            for (uint32_t rank = 0; rank < count; ++rank)
            {
                auto least = 0u;
                for (uint32_t k = 1; k < workers; ++k)
                    if (loads[k] < loads[least]) least = k;
                loads[least] += history[keys[order[rank]]].cost(sampleCount);
            }
            auto critical = 0.0;
            for (uint32_t k = 0; k < workers; ++k)
                critical = std::max(critical, loads[k]);
            // Extra dispatch and scheduling overhead grows with worker count.
            const auto predicted = critical + overhead + 2000.0 * (workers - 2);
            if (predicted < best)
            {
                best = predicted;
                selected = workers;
            }
        }
        // Hysteresis prevents rapid on/off changes around the crossover.
        return selected != 0 && (total - best >= 8000.0)
               && best <= total * 0.88 ? selected : 0;
    }

    void completedBatch(const bool hostPool, const uint64_t wallNs,
                        const uint64_t workNs, const uint64_t longestWorkerNs) noexcept
    {
        auto& overhead = hostPool ? estimatedHostOverheadNs : estimatedLocalOverheadNs;
        auto& cooldown = hostPool ? hostCooldown : localCooldown;
        const auto measured = static_cast<double>(wallNs > longestWorkerNs
                                                   ? wallNs - longestWorkerNs : 0);
        overhead = std::clamp(overhead * 0.8 + measured * 0.2, 5000.0, 500000.0);
        // If scheduling actually made the block slower, back off briefly.
        // Serial passes still update workload measurements during cooldown.
        if (wallNs + 6000 >= workNs)
            cooldown = 12;
    }
};
}
