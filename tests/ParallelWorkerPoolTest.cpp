#include "../source/routing/ParallelWorkerPool.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>

namespace
{
struct Batch
{
    std::array<std::atomic<int>, 9> calls {};
    std::atomic<bool> active { false };
    std::atomic<int>* errors = nullptr;
};

void run(void* context, uint32_t index) noexcept
{
    auto& batch = *static_cast<Batch*>(context);
    if (!batch.active.load(std::memory_order_acquire) || index >= batch.calls.size())
    {
        ++*batch.errors;
        return;
    }
    if (batch.calls[index].fetch_add(1, std::memory_order_relaxed) != 0)
        ++*batch.errors;
    if ((index & 1) != 0)
        for (int i = 0; i < 30; ++i)
            std::atomic_signal_fence(std::memory_order_seq_cst);
}
}

int main()
{
    std::atomic<int> errors { 0 };
    std::array<Batch, 2> batches;
    for (auto& batch : batches) batch.errors = &errors;
    {
        ava::routing::ParallelWorkerPool pool(8);
        for (int iteration = 0; iteration < 250000; ++iteration)
        {
            auto& batch = batches[iteration % 2];
            for (auto& call : batch.calls) call.store(0, std::memory_order_relaxed);
            batch.active.store(true, std::memory_order_release);
            const auto count = uint32_t(2 + iteration % 8);
            if (!pool.dispatch(count, &batch, run)) return 2;
            batch.active.store(false, std::memory_order_release);
            for (uint32_t i = 0; i < batch.calls.size(); ++i)
                if (batch.calls[i].load(std::memory_order_relaxed) != (i < count ? 1 : 0))
                    ++errors;
        }
    }
    if (const auto count = errors.load(); count != 0)
    {
        std::fprintf(stderr, "Parallel worker errors: %d\n", count);
        return 1;
    }
    return 0;
}
