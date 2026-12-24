#include "Processor.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace ava::modules::declick {
namespace {
constexpr double minimumCurvature = 0.000015;
constexpr double minimumPivot = 1.0e-7;
}

void Processor::prepare(const double sampleRate) noexcept
{
    sampleRateHz = (std::isfinite(sampleRate) && sampleRate > 0.0) ? sampleRate : 48000.0;
    setParameters(parameters); // rederive the repair width for this sample rate
    reset();
}

void Processor::reset() noexcept
{
    frames = 0;
    leftRepairedEventCount = 0;
    repairedClickCount.store(0, std::memory_order_relaxed);
    for (auto& channel : channels) {
        channel.input.fill(0.0);
        channel.repaired.fill(0.0);
        channel.lastEventEnd = -1;
    }
}

void Processor::setParameters(const Parameters& p) noexcept
{
    const bool previouslyActive = isActive();
    parameters = p;
    parameters.sensitivity = std::isfinite(parameters.sensitivity)
        ? std::clamp(parameters.sensitivity, 0.01f, 100.0f) : 65.0f;
    parameters.maxWidthMs = std::isfinite(parameters.maxWidthMs)
        ? std::clamp(parameters.maxWidthMs, 0.01f, 5.0f) : 1.0f;
    // Avoid overflowing the integer conversion for unexpected host sample rates.
    const double widthInSamples = double(parameters.maxWidthMs) * 0.001 * sampleRateHz;
    maxWidthSamples = static_cast<int>(std::clamp(std::round(widthInSamples),
                                                 1.0, double(maxRepairWidth)));
    // The stack may bypass this stage without advancing its delay line.
    // Discard old audio when it is re-enabled instead of replaying stale data.
    if (previouslyActive != isActive()) reset();
}

double Processor::sample(const std::array<double, ringSize>& buffer, const std::int64_t index) noexcept
{
    if (index < 0) return 0.0;
    return buffer[static_cast<std::size_t>(index) & ringMask];
}

double Processor::curvature(const Channel& c, const std::int64_t index) noexcept
{
    return std::abs(sample(c.input, index + 1) - 2.0 * sample(c.input, index)
                    + sample(c.input, index - 1));
}

double& Processor::matrixElement(Channel& c, const int row, const int col) noexcept
{
    return c.matrix[static_cast<std::size_t>(row * bandWidth + row - col)];
}

bool Processor::fitModel(const Channel& channel, const std::int64_t edge,
                         const int direction, Model& model) const noexcept
{
    // Build an LPC model from the unmasked context adjacent to each end of a
    // damaged interval, using autocorrelation and regularised Levinson recursion.
    std::array<double, trainingLength> training {};
    double sum = 0.0;
    for (int i = 0; i < trainingLength; ++i) {
        const auto value = sample(channel.repaired, edge + direction * i);
        training[static_cast<std::size_t>(i)] = value;
        sum += value;
    }
    model.mean = sum / trainingLength;

    std::array<double, lpcOrder + 1> r {};
    for (int lag = 0; lag <= lpcOrder; ++lag)
        for (int i = lag; i < trainingLength; ++i)
            r[static_cast<std::size_t>(lag)] +=
                (training[static_cast<std::size_t>(i)] - model.mean)
                * (training[static_cast<std::size_t>(i - lag)] - model.mean);

    const double energy = r[0];
    if (!(energy > 1.0e-12) || !std::isfinite(energy)) return false;
    double predictionError = energy * (1.0 + 0.003);
    model.coefficient.fill(0.0);
    std::array<double, lpcOrder> next {};
    for (int order = 0; order < lpcOrder; ++order) {
        double numerator = r[static_cast<std::size_t>(order + 1)];
        for (int i = 0; i < order; ++i)
            numerator -= model.coefficient[static_cast<std::size_t>(i)]
                         * r[static_cast<std::size_t>(order - i)];
        const double reflection = std::clamp(numerator / std::max(predictionError, 1.0e-12),
                                             -0.97, 0.97);
        for (int i = 0; i < order; ++i)
            next[static_cast<std::size_t>(i)] = model.coefficient[static_cast<std::size_t>(i)]
                - reflection * model.coefficient[static_cast<std::size_t>(order - i - 1)];
        next[static_cast<std::size_t>(order)] = reflection;
        for (int i = 0; i <= order; ++i)
            model.coefficient[static_cast<std::size_t>(i)] = next[static_cast<std::size_t>(i)];
        predictionError = std::max(predictionError * (1.0 - reflection * reflection), 1.0e-12);
    }
    model.coefficientSum = 0.0;
    for (const auto coefficient : model.coefficient)
        model.coefficientSum += coefficient;
    model.valid = true;
    return true;
}

bool Processor::repairGap(Channel& channel, const std::int64_t begin,
                          const std::int64_t end) noexcept
{
    const auto width = static_cast<int>(end - begin + 1);
    if (width < 1 || width > maxRepairWidth || end + trainingLength >= frames)
        return false;

    Model forward, backward;
    if (!fitModel(channel, begin - 1, -1, forward)
        || !fitModel(channel, end + 1, +1, backward)) {
        // Silence/near-silence has no well-conditioned AR model. Use a local
        // Hermite bridge instead; the surrounding clean samples set both
        // endpoint values and slopes, without needing the damaged interior.
        const double x0 = sample(channel.repaired, begin - 1);
        const double x1 = sample(channel.repaired, end + 1);
        const double slope0 = x0 - sample(channel.repaired, begin - 2);
        const double slope1 = sample(channel.repaired, end + 2) - x1;
        const double duration = double(width + 1);
        for (int i = 0; i < width; ++i) {
            const double t = double(i + 1) / duration;
            const double t2 = t * t, t3 = t2 * t;
            const double bridge = (2.0 * t3 - 3.0 * t2 + 1.0) * x0
                + (t3 - 2.0 * t2 + t) * duration * slope0
                + (-2.0 * t3 + 3.0 * t2) * x1
                + (t3 - t2) * duration * slope1;
            if (!std::isfinite(bridge)) return false;
            const auto frame = begin + i;
            channel.repaired[static_cast<std::size_t>(frame) & ringMask] = bridge;
        }
        return true;
    }

    std::fill(channel.matrix.begin(), channel.matrix.begin() + width * bandWidth, 0.0);
    std::fill(channel.rhs.begin(), channel.rhs.begin() + width, 0.0);

    // Normal equations for forward and backward AR residuals, restricted to
    // the unknown samples. The system is SPD and has bandwidth lpcOrder.
    const auto addResidual = [&] (const std::int64_t at, const int direction,
                                  const Model& model) noexcept {
        std::array<int, lpcOrder + 1> indices {};
        std::array<double, lpcOrder + 1> coefficients {};
        int count = 0;
        double known = -model.mean * (1.0 - model.coefficientSum);
        const auto addTerm = [&] (const std::int64_t position, const double coefficient) noexcept {
            if (position >= begin && position <= end) {
                indices[static_cast<std::size_t>(count)] = static_cast<int>(position - begin);
                coefficients[static_cast<std::size_t>(count)] = coefficient;
                ++count;
            } else {
                known += coefficient * sample(channel.repaired, position);
            }
        };
        addTerm(at, 1.0);
        for (int k = 1; k <= lpcOrder; ++k)
            addTerm(at - direction * k,
                    -model.coefficient[static_cast<std::size_t>(k - 1)]);
        for (int a = 0; a < count; ++a) {
            const auto ia = indices[static_cast<std::size_t>(a)];
            const double ca = coefficients[static_cast<std::size_t>(a)];
            channel.rhs[static_cast<std::size_t>(ia)] -= ca * known;
            for (int b = 0; b <= a; ++b) {
                const auto ib = indices[static_cast<std::size_t>(b)];
                const auto row = std::max(ia, ib), col = std::min(ia, ib);
                if (row - col <= lpcOrder)
                    matrixElement(channel, row, col) += ca * coefficients[static_cast<std::size_t>(b)];
            }
        }
    };

    for (std::int64_t i = begin; i <= end + lpcOrder; ++i)
        addResidual(i, 1, forward);
    for (std::int64_t i = begin - lpcOrder; i <= end; ++i)
        addResidual(i, -1, backward);

    // Weak anchoring towards the straight-line estimate makes the inversion
    // well-conditioned during near-silence or highly periodic input.
    const auto leftEdge = sample(channel.repaired, begin - 1);
    const auto rightEdge = sample(channel.repaired, end + 1);
    for (int i = 0; i < width; ++i) {
        constexpr double regularisation = 0.002;
        const double fraction = double(i + 1) / double(width + 1);
        matrixElement(channel, i, i) += regularisation;
        channel.rhs[static_cast<std::size_t>(i)] += regularisation *
            ((1.0 - fraction) * leftEdge + fraction * rightEdge);
    }

    // In-place banded Cholesky, followed by forward/back substitution.
    // All scratch is part of Channel and preallocated at construction.
    for (int i = 0; i < width; ++i) {
        for (int j = std::max(0, i - lpcOrder); j <= i; ++j) {
            double value = matrixElement(channel, i, j);
            for (int k = std::max({0, i - lpcOrder, j - lpcOrder}); k < j; ++k)
                value -= matrixElement(channel, i, k) * matrixElement(channel, j, k);
            if (i == j) {
                if (!std::isfinite(value) || value <= minimumPivot) return false;
                matrixElement(channel, i, i) = std::sqrt(value);
            } else {
                matrixElement(channel, i, j) = value / matrixElement(channel, j, j);
            }
        }
    }

    for (int i = 0; i < width; ++i) {
        double value = channel.rhs[static_cast<std::size_t>(i)];
        for (int j = std::max(0, i - lpcOrder); j < i; ++j)
            value -= matrixElement(channel, i, j) * channel.intermediate[static_cast<std::size_t>(j)];
        channel.intermediate[static_cast<std::size_t>(i)] = value / matrixElement(channel, i, i);
    }
    for (int i = width - 1; i >= 0; --i) {
        double value = channel.intermediate[static_cast<std::size_t>(i)];
        for (int j = i + 1; j < std::min(width, i + lpcOrder + 1); ++j)
            value -= matrixElement(channel, j, i) * channel.rhs[static_cast<std::size_t>(j)];
        channel.rhs[static_cast<std::size_t>(i)] = value / matrixElement(channel, i, i);
    }

    for (int i = 0; i < width; ++i) {
        const auto frame = begin + i;
        const auto original = sample(channel.input, frame);
        const auto estimate = channel.rhs[static_cast<std::size_t>(i)];
        // Reject unstable reconstructions rather than producing a louder click.
        if (!std::isfinite(estimate) || std::abs(estimate) > 8.0 + 8.0 * std::abs(original)) return false;
    }
    for (int i = 0; i < width; ++i) {
        const auto frame = begin + i;
        channel.repaired[static_cast<std::size_t>(frame) & ringMask] =
            channel.rhs[static_cast<std::size_t>(i)];
    }
    return true;
}

void Processor::scan(Channel& channel, const std::int64_t centerEnd, const bool rightChannel) noexcept
{
    if (!rightChannel) leftRepairedEventCount = 0;
    const auto centerBegin = centerEnd - scanHop + 1;
    const auto analysisStart = centerBegin - medianSamples / 2;
    for (int i = 0; i < medianSamples; ++i)
        channel.medianScratch[static_cast<std::size_t>(i)] = curvature(channel, analysisStart + i);
    auto middle = channel.medianScratch.begin() + medianSamples / 2;
    std::nth_element(channel.medianScratch.begin(), middle, channel.medianScratch.end());
    const double median = *middle;
    constexpr double scale = 7.0;
    const double threshold = std::max(minimumCurvature,
        median * (scale + (100.0 - parameters.sensitivity) * 0.19));

    std::int64_t at = centerBegin;
    while (at <= centerEnd) {
        if (at <= channel.lastEventEnd || curvature(channel, at) <= threshold) {
            ++at;
            continue;
        }
        // Group nearby outliers using the lower, hysteretic end threshold.
        const double extentThreshold = threshold * 0.50;
        auto first = at, last = at;
        while (first > 1 && first > at - maxWidthSamples - 2
               && curvature(channel, first - 1) > extentThreshold) --first;
        int quiet = 0;
        while (last < at + maxWidthSamples + 2) {
            if (curvature(channel, last + 1) >= extentThreshold) {
                last += 1;
                quiet = 0;
            } else if (++quiet <= 2) {
                ++last;
            } else {
                last -= 2;
                break;
            }
        }
        auto damagedBegin = first + 1;
        auto damagedEnd = last - 1;
        if (damagedEnd < damagedBegin) damagedBegin = damagedEnd = at;
        const int width = static_cast<int>(damagedEnd - damagedBegin + 1);
        const auto priorEnd = channel.lastEventEnd;
        channel.lastEventEnd = std::max(channel.lastEventEnd, last);
        at = last + 1;
        if (width > maxWidthSamples || damagedBegin <= priorEnd || damagedBegin < 1)
            continue;

        if (repairGap(channel, damagedBegin, damagedEnd)) {
            bool duplicateAcrossStereo = false;
            if (rightChannel) {
                for (int i = 0; i < leftRepairedEventCount; ++i) {
                    const auto& left = leftRepairedEvents[static_cast<std::size_t>(i)];
                    if (damagedBegin <= left.end && left.begin <= damagedEnd) {
                        duplicateAcrossStereo = true;
                        break;
                    }
                }
            } else if (leftRepairedEventCount < scanHop) {
                leftRepairedEvents[static_cast<std::size_t>(leftRepairedEventCount++)] =
                    { damagedBegin, damagedEnd };
            }
            if (!duplicateAcrossStereo)
            {
                constexpr std::uint64_t maxCount = 9999999;
                auto count = repairedClickCount.load(std::memory_order_relaxed);
                while (!repairedClickCount.compare_exchange_weak(count,
                    count >= maxCount ? 0 : count + 1, std::memory_order_relaxed)) {}
            }
        }
    }
}

double Processor::processChannel(Channel& channel, const double input, const std::int64_t frame, const bool rightChannel) noexcept
{
    const auto index = static_cast<std::size_t>(frame) & ringMask;
    channel.input[index] = input;
    channel.repaired[index] = input;
    if ((frame + 1) % scanHop == 0 && frame >= scanLead + scanHop - 1)
        scan(channel, frame - scanLead, rightChannel);
    if (frame < latencySamples) return 0.0;
    const auto delayed = static_cast<std::size_t>(frame - latencySamples) & ringMask;
    return parameters.delta ? channel.input[delayed] - channel.repaired[delayed]
                            : channel.repaired[delayed];
}

void Processor::process(double& left, double& right, const bool stereo) noexcept
{
    const auto frame = frames++;
    const double resultLeft = processChannel(channels[0], std::isfinite(left) ? left : 0.0, frame, false);
    const double resultRight = stereo
        ? processChannel(channels[1], std::isfinite(right) ? right : 0.0, frame, true) : resultLeft;
    left = resultLeft;
    right = resultRight;
}
}
