#pragma once

// Host-independent worker pool for VST3. All workers are allocated in prepare,
// but a batch wakes only the number it needs; unused workers stay asleep.
// The audio thread is a participant and may take a delayed worker's slot.
#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
#include <immintrin.h>
#endif

namespace ava::routing
{
class ParallelWorkerPool final
{
public:
    explicit ParallelWorkerPool(const unsigned workerCount)
    {
        slots.reserve(workerCount);
        workers.reserve(workerCount);
        for (unsigned i = 0; i < workerCount; ++i)
            slots.emplace_back(std::make_unique<WorkerSlot>());
        for (unsigned i = 0; i < workerCount; ++i)
            workers.emplace_back([this, i] { workerLoop(i); });
    }

    ~ParallelWorkerPool()
    {
        stopping.store(true, std::memory_order_release);
        for (auto& slot : slots)
        {
            slot->generation.fetch_add(1, std::memory_order_release);
            slot->generation.notify_one();
        }
        for (auto& worker : workers)
            if (worker.joinable()) worker.join();
    }

    unsigned workerCount() const noexcept { return static_cast<unsigned>(workers.size()); }
    ParallelWorkerPool(const ParallelWorkerPool&) = delete;
    ParallelWorkerPool& operator=(const ParallelWorkerPool&) = delete;

    // Synchronous. False implies no work ran. count includes the audio thread.
    // Each callback index runs exactly once on some thread. All shared input
    // buffers must remain valid until this function returns.
    bool dispatch(uint32_t count, void* context,
                  void (*callback)(void*, uint32_t) noexcept) noexcept
    {
        if (count < 2 || count > workerCount() + 1
            || inFlight.test_and_set(std::memory_order_acquire))
            return false;

        target.store(context, std::memory_order_relaxed);
        execute.store(callback, std::memory_order_relaxed);
        completed.store(0, std::memory_order_relaxed);
        for (uint32_t index = 0; index + 1 < count; ++index)
        {
            auto& slot = *slots[index];
            const auto generation = slot.generation.load(std::memory_order_relaxed) + 1;
            slot.state.store(generation << 1, std::memory_order_relaxed);
            slot.generation.store(generation, std::memory_order_release);
            slot.generation.notify_one();
        }

        callback(context, 0);
        completed.fetch_add(1, std::memory_order_release);
        // A worker may not have been scheduled yet. Rather than block the
        // realtime caller waiting for wakeup, claim its unstarted slot.
        for (uint32_t index = 0; index + 1 < count; ++index)
        {
            auto& slot = *slots[index];
            auto expected = slot.generation.load(std::memory_order_relaxed) << 1;
            if (slot.state.compare_exchange_strong(expected, expected | 1,
                                     std::memory_order_acq_rel))
            {
                callback(context, index + 1);
                completed.fetch_add(1, std::memory_order_release);
            }
        }
        // The audio thread must never sleep on an unbounded atomic wait or
        // acquire a mutex. A short processor-local pause limits cache traffic;
        // an occasional yield gives preempted workers a chance to finish.
        unsigned spins = 0;
        while (completed.load(std::memory_order_acquire) != count)
        {
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
            _mm_pause();
#elif defined(__aarch64__) && (defined(__clang__) || defined(__GNUC__))
            __asm__ __volatile__("yield" ::: "memory");
#else
            std::atomic_signal_fence(std::memory_order_acq_rel);
#endif
            if ((++spins & 4095u) == 0u)
                std::this_thread::yield();
        }
        inFlight.clear(std::memory_order_release);
        return true;
    }

private:
    struct WorkerSlot
    {
        std::atomic<uint64_t> generation { 0 };
        // Include the batch in the claim so a delayed worker cannot claim a
        // slot that has already been reused by a later dispatch.
        // The low bit marks a claimed slot; the remaining bits identify the batch.
        std::atomic<uint64_t> state { 0 };
    };

    void workerLoop(const uint32_t workerIndex) noexcept
    {
        auto& slot = *slots[workerIndex];
        uint64_t observed = 0;
        for (;;)
        {
            slot.generation.wait(observed, std::memory_order_acquire);
            if (stopping.load(std::memory_order_acquire)) return;
            observed = slot.generation.load(std::memory_order_acquire);
            auto expected = observed << 1;
            if (!slot.state.compare_exchange_strong(expected, expected | 1,
                                                    std::memory_order_acq_rel))
                continue;
            auto* const context = target.load(std::memory_order_relaxed);
            const auto callback = execute.load(std::memory_order_relaxed);
            callback(context, workerIndex + 1);
            completed.fetch_add(1, std::memory_order_release);
        }
    }

    std::vector<std::unique_ptr<WorkerSlot>> slots;
    std::vector<std::thread> workers;
    std::atomic_flag inFlight = ATOMIC_FLAG_INIT;
    std::atomic<bool> stopping { false };
    std::atomic<uint32_t> completed { 0 };
    using Callback = void (*)(void*, uint32_t) noexcept;
    std::atomic<void*> target { nullptr };
    std::atomic<Callback> execute { nullptr };
};
}
