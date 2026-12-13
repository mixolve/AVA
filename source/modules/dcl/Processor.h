#pragma once

#include "Parameters.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace ava::modules::declick {

// Event-driven, banded least-squares AR reconstruction. No FFT, external
// libraries, allocations, locks, or runtime-sized matrix operations in audio.
// Written independently from first principles; no FFmpeg code is included.
class Processor final {
public:
    static constexpr int latencySamples = 2560;
    // 5 ms at 384 kHz: bounded scratch storage, allocated with the processor.
    static constexpr int maxRepairWidth = 1920;
    static constexpr int lpcOrder = 20;

    void prepare(double sampleRate) noexcept;
    void reset() noexcept;
    void setParameters(const Parameters& p) noexcept;
    bool isActive() const noexcept { return !parameters.hidden && !parameters.bypassed; }
    int getLatencySamples() const noexcept { return isActive() ? latencySamples : 0; }
    void process(double& left, double& right, bool stereo) noexcept;
    std::uint64_t getRepairedClickCount() const noexcept { return repairedClickCount.load(std::memory_order_relaxed); }
    // Reset only the informational count; keep signal history and LPC state intact.
    void clearRepairedClickCount() noexcept { repairedClickCount.store(0, std::memory_order_relaxed); }

private:
    static constexpr int ringSize = 8192;
    static constexpr int ringMask = ringSize - 1;
    static constexpr int scanHop = 64;
    // Leaves enough future context for a full-width event and both LPC models.
    // Keep scanLead < latencySamples so repair finishes before output is emitted.
    static constexpr int scanLead = 2304;
    static constexpr int trainingLength = 256;
    static constexpr int medianSamples = 384;
    static constexpr int bandWidth = lpcOrder + 1;

    struct Model {
        std::array<double, lpcOrder> coefficient {};
        double mean = 0.0;
        double coefficientSum = 0.0;
        bool valid = false;
    };
    struct Channel {
        std::array<double, ringSize> input {};
        std::array<double, ringSize> repaired {};
        std::array<double, maxRepairWidth * bandWidth> matrix {};
        std::array<double, maxRepairWidth> rhs {};
        std::array<double, maxRepairWidth> intermediate {};
        std::array<double, medianSamples> medianScratch {};
        std::int64_t lastEventEnd = -1;
    };

    static double sample(const std::array<double, ringSize>& buffer, std::int64_t index) noexcept;
    static double curvature(const Channel& c, std::int64_t index) noexcept;
    static double& matrixElement(Channel& c, int row, int col) noexcept;
    bool fitModel(const Channel& c, std::int64_t edge, int direction, Model& model) const noexcept;
    bool repairGap(Channel& c, std::int64_t begin, std::int64_t end) noexcept;
    void scan(Channel& c, std::int64_t centerEnd, bool rightChannel) noexcept;
    double processChannel(Channel& c, double input, std::int64_t frame, bool rightChannel) noexcept;

    Parameters parameters;
    double sampleRateHz = 48000.0;
    int maxWidthSamples = 48;
    std::array<Channel, 2> channels {};
    std::int64_t frames = 0;
    struct RepairedInterval { std::int64_t begin = 0, end = -1; };
    // The two channels are scanned consecutively at the same sample index.
    // Avoid counting the same physical click twice if both channels repair it.
    std::array<RepairedInterval, scanHop> leftRepairedEvents {};
    int leftRepairedEventCount = 0;
    std::atomic<std::uint64_t> repairedClickCount { 0 };
};

}
