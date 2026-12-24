#include "Splitter.h"

#include <algorithm>
#include <cmath>

namespace ava::crossover
{
namespace
{
constexpr double qA = 0.541196100146197;
constexpr double qB = 1.306562964876377;
constexpr double minFrequency = 10.0;
constexpr double minSplitGapHz = 1.0;
constexpr double nyquistMargin = 0.499;
constexpr double pi = 3.14159265358979323846;
}

double Splitter::clampFrequency(const double frequency, const double sampleRate)
{
    return std::clamp(frequency, minFrequency, nyquistMargin * sampleRate);
}

Splitter::BiquadCoefficients Splitter::makeFilter(const Pass pass, const double sampleRate,
                                                  const double frequency, const double q)
{
    const auto w0 = 2.0 * pi * clampFrequency(frequency, sampleRate) / sampleRate;
    const auto cs = std::cos(w0);
    const auto alpha = std::sin(w0) / (2.0 * q);
    const auto edge = pass == Pass::low ? 1.0 - cs : 1.0 + cs;

    const auto b0 = edge * 0.5;
    const auto b1 = pass == Pass::low ? edge : -edge;
    const auto a0 = 1.0 + alpha;
    const auto a1 = -2.0 * cs;
    const auto a2 = 1.0 - alpha;

    return { b0 / a0, b1 / a0, b0 / a0, a1 / a0, a2 / a0 };
}

Splitter::Cascade Splitter::makeCascade(const Pass pass, const double sampleRate, const double frequency)
{
    const auto first = makeFilter(pass, sampleRate, frequency, qA);
    const auto second = makeFilter(pass, sampleRate, frequency, qB);
    return { first, second, first, second };
}

size_t Splitter::compIndex(const size_t splitIndex, const size_t rangeIndex)
{
    return (splitIndex * (splitIndex - 1)) / 2 + rangeIndex;
}

double Splitter::processCascade(double input, const Cascade& coefficients, CascadeState& state)
{
    auto output = input;

    for (size_t stageIndex = 0; stageIndex < coefficients.size(); ++stageIndex)
    {
        const auto& stageCoefficients = coefficients[stageIndex];
        auto& stageState = state[stageIndex];

        const auto t = stageCoefficients.b0 * output + stageState.s1;
        stageState.s1 = stageCoefficients.b1 * output - stageCoefficients.a1 * t + stageState.s2;
        stageState.s2 = stageCoefficients.b2 * output - stageCoefficients.a2 * t;
        output = t;
    }

    return output;
}

Splitter::SplitFrequencies Splitter::constrainSplitFrequencies(const SplitFrequencies& sourceFrequencies,
                                                                 const double sampleRate)
{
    SplitFrequencies constrained {};
    const auto maxFrequency = nyquistMargin * sampleRate;

    for (size_t splitIndex = 0; splitIndex < constrained.size(); ++splitIndex)
    {
        const auto lowerBound = splitIndex == 0 ? minFrequency
                                                : constrained[splitIndex - 1] + minSplitGapHz;
        const auto remainingSplits = static_cast<double>(constrained.size() - splitIndex - 1);
        const auto upperBound = std::max(lowerBound, maxFrequency - (remainingSplits * minSplitGapHz));
        constrained[splitIndex] = std::clamp(sourceFrequencies[splitIndex], lowerBound, upperBound);
    }

    return constrained;
}

void Splitter::prepare(const double sampleRate)
{
    currentSampleRate = sampleRate;

    for (size_t splitIndex = 0; splitIndex < numSplits; ++splitIndex)
        updateSplit(splitIndex, frequencies[splitIndex]);

    targetLowpass = lowpassCoefficients;
    targetHighpass = highpassCoefficients;
    coefficientRampRemaining = 0;
    reset();
}

void Splitter::reset()
{
    mainLpLeft = {};
    mainLpRight = {};
    mainHpLeft = {};
    mainHpRight = {};
    compLpLeft = {};
    compLpRight = {};
    compHpLeft = {};
    compHpRight = {};
}

void Splitter::setSplitFrequencies(const SplitFrequencies& newFrequencies, const bool immediate)
{
    frequencies = constrainSplitFrequencies(newFrequencies, currentSampleRate);
    const auto previousLowpass = lowpassCoefficients, previousHighpass = highpassCoefficients;
    for (size_t split = 0; split < numSplits; ++split) updateSplit(split, frequencies[split]);
    targetLowpass = lowpassCoefficients; targetHighpass = highpassCoefficients;
    if (immediate)
    {
        coefficientRampRemaining = 0;
        reset();
        return;
    }
    lowpassCoefficients = previousLowpass; highpassCoefficients = previousHighpass;
    coefficientRampRemaining = std::max(1, int(currentSampleRate * 0.005));
}

void Splitter::setActiveSplitCount(const size_t newActiveSplitCount)
{
    activeSplitCount = std::min(newActiveSplitCount, numSplits);
    reset();
}

void Splitter::updateSplit(const size_t splitIndex, const double frequency)
{
    lowpassCoefficients[splitIndex] = makeCascade(Pass::low, currentSampleRate, frequency);
    highpassCoefficients[splitIndex] = makeCascade(Pass::high, currentSampleRate, frequency);
}

Splitter::RangeArray Splitter::processSample(const double leftInput, const double rightInput)
{
    if (coefficientRampRemaining > 0) {
        const auto advance = [&](auto& current, const auto& target) {
            for (size_t split = 0; split < numSplits; ++split)
                for (size_t stage = 0; stage < current[split].size(); ++stage) {
                    auto& c = current[split][stage]; const auto& t = target[split][stage];
                    c.b0 += (t.b0 - c.b0) / coefficientRampRemaining;
                    c.b1 += (t.b1 - c.b1) / coefficientRampRemaining;
                    c.b2 += (t.b2 - c.b2) / coefficientRampRemaining;
                    c.a1 += (t.a1 - c.a1) / coefficientRampRemaining;
                    c.a2 += (t.a2 - c.a2) / coefficientRampRemaining;
                }
        };
        advance(lowpassCoefficients, targetLowpass); advance(highpassCoefficients, targetHighpass);
        --coefficientRampRemaining;
    }
    RangeArray ranges {};

    auto remainderLeft = leftInput;
    auto remainderRight = rightInput;

    for (size_t splitIndex = 0; splitIndex < activeSplitCount; ++splitIndex)
    {
        ranges[splitIndex].left = processCascade(remainderLeft, lowpassCoefficients[splitIndex], mainLpLeft[splitIndex]);
        ranges[splitIndex].right = processCascade(remainderRight, lowpassCoefficients[splitIndex], mainLpRight[splitIndex]);
        remainderLeft = processCascade(remainderLeft, highpassCoefficients[splitIndex], mainHpLeft[splitIndex]);
        remainderRight = processCascade(remainderRight, highpassCoefficients[splitIndex], mainHpRight[splitIndex]);
    }

    ranges[activeSplitCount].left = remainderLeft;
    ranges[activeSplitCount].right = remainderRight;

    for (size_t rangeIndex = 0; rangeIndex < activeSplitCount; ++rangeIndex)
    {
        auto compensatedLeft = ranges[rangeIndex].left;
        auto compensatedRight = ranges[rangeIndex].right;

        for (size_t splitIndex = rangeIndex + 1; splitIndex < activeSplitCount; ++splitIndex)
        {
            const auto compensatorIndex = compIndex(splitIndex, rangeIndex);
            compensatedLeft = processCascade(compensatedLeft, lowpassCoefficients[splitIndex], compLpLeft[compensatorIndex])
                            + processCascade(compensatedLeft, highpassCoefficients[splitIndex], compHpLeft[compensatorIndex]);
            compensatedRight = processCascade(compensatedRight, lowpassCoefficients[splitIndex], compLpRight[compensatorIndex])
                             + processCascade(compensatedRight, highpassCoefficients[splitIndex], compHpRight[compensatorIndex]);
        }

        ranges[rangeIndex].left = compensatedLeft;
        ranges[rangeIndex].right = compensatedRight;
    }

    return ranges;
}
}
