#include "Processor.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace ava::modules::sat
{
void Processor::HalfBand::prepare(size_t halfLength)
{
    radius = halfLength;
    double sum = 0;
    for (size_t i = 0; i < 2 * radius; ++i)
    {
        const auto phase = double(i) + 0.5 - double(radius);
        const auto x = std::numbers::pi * phase;
        const auto angle = x / double(radius);
        const auto window = 0.42 + 0.5 * std::cos(angle) + 0.08 * std::cos(2 * angle);
        taps[i] = window * std::sin(x) / x;
        sum += taps[i];
    }
    for (auto& tap : taps) tap /= sum;
}

double Processor::HalfBand::filter(const std::array<double, 32>& history, size_t index) const noexcept
{
    double sum = 0;
    for (size_t i = 0; i < radius; ++i)
        sum += taps[i] * (history[(index - i) & 31] + history[(index - (2 * radius - 1 - i)) & 31]);
    return sum;
}

void Processor::prepare(double sampleRate)
{
    const auto rate = std::max(1.0, sampleRate);
    sampleRateHz = rate;
    smoothRate = -std::expm1(-1.0 / (rate * 0.003));
    dcRate = -std::expm1(-2 * std::numbers::pi * 8.0 / rate);
    // Remove DC only from the generated even harmonics. The original peak-
    // referenced polynomials produce a false DC pulse after an impulse, which
    // PluginDoctor interprets as a frequency-dependent (EQ-like) response.
    // An independent 1 Hz high-pass keeps the musical harmonic content intact
    // while preventing that pulse and leaving the user DC switch independent.
    evenHarmonicDcRate = -std::expm1(-2 * std::numbers::pi * 1.0 / rate);
    rmsRate = -std::expm1(-1.0 / (rate * 0.25));
    gainRate = -std::expm1(-1.0 / (rate * 0.08));
    // Harmonic peak tracking retains its own 40 ms decay; the user-adjustable
    // IMPACT release must not change the H1-H8 Chebyshev amplitude reference.
    harmonicRelease = std::exp(-1.0 / (rate * 0.04));
    harmonicPeakHoldSamples = static_cast<int>(rate * 0.04);
    harmonicQuietHoldSamples = std::max(1, static_cast<int>(rate * 0.0007));
    harmonicQuietDecay = std::exp(-1.0 / (rate * 0.0003));
    harmonicWakeRate = -std::expm1(-1.0 / (rate * 0.0001));
    // Each pair contributes 2 * radius / 2^stage samples at the input rate.
    for (size_t i = 0; i < kernels.size(); ++i)
        kernels[i].prepare(size_t(latency[i + 1] - latency[i]) * (size_t(1) << i) / 2);
    reset();
}

void Processor::reset() noexcept
{
    channels = {};
    sideChannel = {};
    lrInputPower = {};
    lrOutputPower = {};
    lrGain = {1.0, 1.0};
    delayIndex = 0;
    peak = inputPower = wetPower = 0;
    compensation = 1;
    running = false;
    current = target;
}

void Processor::setParameters(const Parameters& p) noexcept
{
    const auto nextStages = size_t(std::clamp(p.oversample, 0, int(kernels.size())));
    const bool active = !p.hidden && !p.bypassed;
    const bool restart = nextStages != stages || enabled != active;
    stages = nextStages;
    enabled = active;
    target.inGain = std::pow(10.0, p.inGainDb / 20.0);
    target.even = p.even * 0.01;
    target.odd = p.odd * 0.01;
    for (size_t i = 0; i < target.harmonics.size(); ++i)
    {
        const auto magnitude = p.harmonicsDb[i] <= harmonicOffDb
            ? 0.0 : std::pow(10.0, p.harmonicsDb[i] / 20.0);
        // INV reverses only this harmonic's polarity; use the existing
        // coefficient smoothing so a live 180-degree flip does not click.
        target.harmonics[i] = p.harmonicPhaseInverted[i] ? -magnitude : magnitude;
    }
    if (current.makeSideMs == 0.0 && target.makeSideMs == 0.0 && p.makeSideMs > 0.0f)
        sideChannel = {};
    target.makeSideMs = p.makeSideMs * 0.01;
    if (current.makeSideLr == 0.0 && target.makeSideLr == 0.0 && p.makeSideLr > 0.0f)
    {
        lrInputPower = {};
        lrOutputPower = {};
        lrGain = {1.0, 1.0};
    }
    target.makeSideLr = p.makeSideLr * 0.01;
    target.dynamics = p.dynamics * 0.01;
    const auto attackSeconds = std::max(0.0, double(p.dynamicsAttackMs) * 0.001);
    const auto releaseSeconds = std::max(0.001, double(p.dynamicsReleaseMs) * 0.001);
    target.dynamicsAttackCoeff = attackSeconds <= 0.0
        ? 1.0 : -std::expm1(-1.0 / (sampleRateHz * attackSeconds));
    target.dynamicsReleaseCoeff = std::exp(-1.0 / (sampleRateHz * releaseSeconds));
    target.dynamicsSensitivity = std::pow(10.0, double(p.dynamicsSensitivityDb) / 20.0);
    target.dynamicsKneeDb = std::clamp(double(p.dynamicsKneeDb), 0.0, 60.0);
    target.mix = p.mix * 0.01;
    target.output = std::pow(10.0, p.outputDb / 20.0);
    target.delta = p.delta ? 1 : 0;
    target.dc = p.dc ? 1 : 0;
    target.ag = p.autoGain ? 1 : 0;
    if (restart) reset();
    if (!running) current = target;
}

void Processor::smooth() noexcept
{
    const auto step = [this](double& value, double goal)
    {
        value += smoothRate * (goal - value);
        if (std::abs(goal - value) < 1.0e-10) value = goal;
    };
    step(current.inGain, target.inGain);
    step(current.even, target.even);
    step(current.odd, target.odd);
    for (size_t i = 0; i < current.harmonics.size(); ++i)
        step(current.harmonics[i], target.harmonics[i]);
    step(current.makeSideMs, target.makeSideMs);
    step(current.makeSideLr, target.makeSideLr);
    step(current.dynamics, target.dynamics);
    step(current.dynamicsAttackCoeff, target.dynamicsAttackCoeff);
    step(current.dynamicsReleaseCoeff, target.dynamicsReleaseCoeff);
    step(current.dynamicsSensitivity, target.dynamicsSensitivity);
    step(current.dynamicsKneeDb, target.dynamicsKneeDb);
    step(current.mix, target.mix);
    step(current.output, target.output);
    step(current.delta, target.delta);
    step(current.dc, target.dc);
    step(current.ag, target.ag);
}

double Processor::updateHarmonicReference(Channel& channel, double input) const noexcept
{
    // Hold the amplitude over a waveform cycle. Without the hold, updating
    // the reference at every sample modulates the correction polynomial and
    // reintroduces unwanted lower harmonics.
    const auto magnitude = std::abs(input);
    if (magnitude >= channel.harmonicPeak)
    {
        channel.harmonicPeak = magnitude;
        channel.harmonicPeakHold = harmonicPeakHoldSamples;
    }
    else if (channel.harmonicPeak > 0.0 && magnitude >= 0.995 * channel.harmonicPeak)
    {
        // The sampled peaks of a steady sine do not all reach precisely the
        // same value. Refresh the hold on near-peaks rather than repeatedly
        // releasing the reference and snapping it back to the next peak.
        // Those 40 ms envelope jumps amplitude-modulate the harmonic
        // polynomials and create wide spectral skirts around the harmonics.
        channel.harmonicPeakHold = harmonicPeakHoldSamples;
    }
    else if (channel.harmonicPeakHold > 0)
        --channel.harmonicPeakHold;
    else
        channel.harmonicPeak *= harmonicRelease;

    // The held peak must not leave an even-order DC offset ringing into
    // silence. Gate the reference after sustained near-silence, but keep it
    // steady across normal sine-wave zero crossings (including at 5 Hz).
    const auto quiet = magnitude < std::max(1.0e-10, 0.01 * channel.harmonicPeak);
    if (quiet)
    {
        if (channel.quietSamples < harmonicQuietHoldSamples)
            ++channel.quietSamples;
        else
            channel.harmonicPresence *= harmonicQuietDecay;
    }
    else
    {
        channel.quietSamples = 0;
        channel.harmonicPresence += harmonicWakeRate * (1.0 - channel.harmonicPresence);
    }
    return std::min(1.0, channel.harmonicPeak) * channel.harmonicPresence;
}

Processor::ShapedSample Processor::residual(double input, double inGain, double amount, bool evenOnly,
                                            double harmonicReference, double harmonicBias,
                                            bool includeHarmonics) const noexcept
{
    // MAKE SIDE LR biases the saturator's transfer curve, not the H1-H8
    // generators. Their amplitude-aware polynomials must receive the original
    // (unbiased) sample to avoid turning the harmonic generators into mostly the
    // input fundamental when the channel biases are enabled.
    const auto unbiasedInput = input - harmonicBias;
    // Negative IN GAIN attenuates the signal feeding H2-H8. The H1 source
    // stays at its user-set level, as before. Leave the 0..+48 dB harmonic
    // response unchanged so existing SAT settings retain their sound.
    const auto harmonicInputGain = std::min(1.0, inGain);
    const auto x = std::clamp(unbiasedInput * harmonicInputGain, -1.0, 1.0);
    const auto effectiveReference = harmonicReference * harmonicInputGain;
    const auto a2 = effectiveReference * effectiveReference;
    const auto& h = current.harmonics;

    // Recurrence for amplitude-aware Chebyshev polynomials Pn = A^n Tn(x/A):
    // P0=1, P1=x, Pn=2*x*P(n-1)-A^2*P(n-2).
    // For a stable sine of peak A, Hn produces order n with amplitude A^n.
    // This avoids the large lower-order leakage from fixed full-scale Tn(x)
    // at sub-full-scale levels. Musical multi-tone signals still intermodulate.
    // H1 is the separate, latency-aligned source of the wet path; only H2-H8
    // are generated here, so the input fundamental is never added twice.
    double harmonicEven = 0.0;
    double harmonicOdd = 0.0;
    if (includeHarmonics)
    {
        double pPrevious = 1.0;
        double pCurrent = x;
        double zeroPrevious = 1.0;
        double zeroCurrent = 0.0;
        // An even Chebyshev polynomial P2k(0) is nonzero for nonzero A.
        // With a peak hold, this constant continues to play into silence:
        // e.g. H2 emits -A^2 after a one-sample impulse. Remove that constant
        // before AC-coupling the even-harmonic branch at the output rate.
        // For a stable sine, the 2k harmonic itself remains unchanged.
        for (size_t index = 1; index < h.size(); ++index)
        {
            const auto pNext = 2.0 * x * pCurrent - a2 * pPrevious;
            const auto zeroNext = -a2 * zeroPrevious;
            if ((index & 1u) != 0u) harmonicEven += h[index] * (pNext - zeroNext);
            else harmonicOdd += h[index] * pNext;
            pPrevious = pCurrent;
            pCurrent = pNext;
            zeroPrevious = zeroCurrent;
            zeroCurrent = zeroNext;
        }
    }
    double even = 0.0, odd = 0.0;
    // The LR bias is an independent input to the nonlinear transfer curve.
    // IN GAIN=0 dB must not bypass that curve while MAKE SIDE LR is enabled:
    // opposite biases must still produce different L/R distortion residuals.
    // When MAKE SIDE LR is off, retain the previous 0..+48 dB response.
    const auto biasAmount = std::clamp(std::abs(harmonicBias * inGain), 0.0, 1.0);
    if (inGain > 1.0 || biasAmount > 0.0)
    {
        // Keep the rational shape fixed and drive it with actual input gain.
        // The inverse gain returns the residual to the original signal scale.
        constexpr double a = 0.8;
        constexpr double shapeSquared = a * a;
        const auto driven = input * inGain;
        const auto limited = std::clamp(driven, -1.0, 1.0);
        const auto squared = limited * limited;
        const auto denominator = 1.0 - shapeSquared * squared;
        auto evenPart = -a * squared * (1.0 - shapeSquared) / denominator;
        auto oddPart = -shapeSquared * limited * (1.0 - squared) / denominator;
        const auto excess = std::abs(driven) - 1.0;
        if (excess > 0.0)
        {
            // Continue both half-waves with matching slopes beyond full scale.
            const auto tail = 4.0 * a * excess;
            const auto positive = (1.0 - a) * excess / (1.0 + a + tail);
            const auto negative = (1.0 + a) * excess / (1.0 - a + tail);
            evenPart += 0.5 * (positive - negative);
            oddPart += limited * (0.5 * (positive + negative) - excess);
        }
        // Keep the former 0..+48 dB drive response exactly. Below 0 dB,
        // no negative distortion blend is generated: the reduced input level
        // instead attenuates the saturator's response. The bias component
        // remains independent of input gain and does not grow as 1/gain^2.
        const auto inversePositiveGain = 1.0 / std::max(1.0, inGain);
        const auto driveBlend = amount * (1.0 - inversePositiveGain) * inversePositiveGain;
        const auto biasBlend = amount * biasAmount * inversePositiveGain * inversePositiveGain;
        const auto blend = driveBlend + biasBlend;
        even += blend * evenPart;
        odd += blend * oddPart;
    }
    // MAKE SIDE LR creates side information only through the different
    // transfer curves of the oppositely biased L/R saturators. The H2-H8
    // generators use the unbiased input and retain their own INV polarity;
    // do not flip their right-channel polarity as MAKE SIDE LR increases.
    // IMPACT still scales the saturator and both harmonic branches equally.
    return {amount * (evenOnly ? 0.0 : current.odd * harmonicOdd)
                + current.even * even
                + (evenOnly ? 0.0 : current.odd * odd),
            amount * current.even * harmonicEven};
}

Processor::ShapedSample Processor::oversampled(Channel& channel, double input, size_t level,
                                                const Transfer& transfer) const noexcept
{
    if (level == stages)
    {
        if (transfer.halfWaveSide)
        {
            // MAKE SIDE MS: rectify the Mid at the *oversampled* rate,
            // independently saturate its positive and negative half-waves,
            // and take the difference of their NEW distortion components.
            // Residuals exclude the input's linear component, so H1 / dry Mid
            // cannot leak into this Side generator when no distortion exists.
            const auto positive = residual(std::max(0.0, input), transfer.inGain,
                                           transfer.amount, false,
                                           transfer.harmonicReference);
            const auto negative = residual(std::min(0.0, input), transfer.inGain,
                                           transfer.amount, false,
                                           transfer.harmonicReference);
            return {positive.remainder - negative.remainder,
                    positive.evenHarmonic - negative.evenHarmonic};
        }
        auto shaped = residual(input + transfer.bias, transfer.inGain, transfer.amount,
                               transfer.evenOnly, transfer.harmonicReference,
                               transfer.bias, true);
        shaped.remainder -= transfer.origin;
        return shaped;
    }
    auto& state = channel.filters[level];
    const auto& kernel = kernels[level];
    const auto index = state.index;
    const auto delayed = (index - kernel.radius) & 31;
    state.input[index] = input;
    const auto even = oversampled(channel, state.input[delayed], level + 1, transfer);
    state.even[index] = even.remainder;
    state.evenHarmonicEven[index] = even.evenHarmonic;
    const auto odd = oversampled(channel, kernel.filter(state.input, index), level + 1, transfer);
    // Decimate both streams with identical latency and filters.
    const auto output = ShapedSample {
        0.5 * (state.even[delayed] + kernel.filter(state.odd, index - 1)),
        0.5 * (state.evenHarmonicEven[delayed]
               + kernel.filter(state.evenHarmonicOdd, index - 1))
    };
    state.odd[index] = odd.remainder;
    state.evenHarmonicOdd[index] = odd.evenHarmonic;
    state.index = (index + 1) & 31;
    return output;
}

void Processor::process(double& left, double& right, bool stereo) noexcept
{
    running = true;
    smooth();
    const auto delay = size_t(getLatencySamples());
    const std::array<double, 2> input {left, right};
    std::array<double, 2> dry {}, wet {};
    const auto inputPeak = std::max(std::abs(left), std::abs(right));
    if (inputPeak >= peak)
        peak += current.dynamicsAttackCoeff * (inputPeak - peak);
    else
        peak = std::max(inputPeak, peak * current.dynamicsReleaseCoeff);
    // KNEE is the 10%-to-90% width in dB, centered on THRESH at 50%.
    // The old ~38.17 dB curve remains available for loaded projects;
    // the new 12 dB default uses the narrower knee specified by the user.
    // Zero is a hard transition; larger values give a smoother response.
    double loudness = peak / (peak + current.dynamicsSensitivity);
    if (std::abs(current.dynamicsKneeDb - double(dynamicsOriginalKneeWidthDb)) > 0.0001)
    {
        if (current.dynamicsKneeDb < 0.01)
            loudness = peak > current.dynamicsSensitivity ? 1.0
                     : peak < current.dynamicsSensitivity ? 0.0 : 0.5;
        else
        {
            // Working with a ratio <= 1 avoids overflow at narrow knees.
            const auto ratio = peak / current.dynamicsSensitivity;
            const auto slope = double(dynamicsOriginalKneeWidthDb) / current.dynamicsKneeDb;
            if (ratio <= 1.0)
            {
                const auto scaled = std::pow(ratio, slope);
                loudness = scaled / (1.0 + scaled);
            }
            else
            {
                const auto scaled = std::pow(1.0 / ratio, slope);
                loudness = 1.0 / (1.0 + scaled);
            }
        }
    }
    const auto weight = current.dynamics >= 0 ? loudness : 1.0 - loudness;
    const auto amount = 1.0 - std::abs(current.dynamics) * (1.0 - weight);
    const auto inGain = current.inGain;
    // H1 is the original signal in the wet path, not an extra harmonic.
    // It is independent of IMPACT, EVEN/ODD and MAKE SIDE polarity.
    const auto sourceGain = current.harmonics[0];
    for (size_t i = 0; i < channels.size(); ++i)
    {
        auto& channel = channels[i];
        dry[i] = delay == 0 ? input[i] : channel.dry[delayIndex];
        channel.dry[delayIndex] = input[i];
        Transfer transfer {inGain, amount};
        transfer.harmonicReference = updateHarmonicReference(channel, input[i]);
        if (stereo && current.makeSideLr > 0.0)
        {
            // residual() takes input-referred samples. Divide the bias by
            // IN GAIN so the shaper receives input * inGain + signedBias.
            const auto inputBias = current.makeSideLr / inGain;
            transfer.bias = i == 0 ? inputBias : -inputBias;
            // The sign of the bias, not an artificial channel polarity flip,
            // makes the two nonlinear transfer curves different. Even/odd
            // The saturator and H2-H8 retain their normal polarity in both channels.
            // Remove only the biased saturator's DC baseline. Subtracting
            // the harmonic generators' value at zero would destroy H2/H4's
            // zero-mean cancellation and reintroduce an unwanted DC term.
            transfer.origin = residual(transfer.bias, inGain, amount,
                                       false, transfer.harmonicReference,
                                       transfer.bias, false).remainder;
        }
        const auto shaped = oversampled(channel, input[i], 0, transfer);
        channel.evenHarmonicDc += evenHarmonicDcRate
            * (shaped.evenHarmonic - channel.evenHarmonicDc);
        const auto added = shaped.remainder + shaped.evenHarmonic - channel.evenHarmonicDc;
        channel.dc += dcRate * (added - channel.dc);
        wet[i] = sourceGain * dry[i] + (added - current.dc * channel.dc);
    }
    if (++delayIndex >= delay) delayIndex = 0;

    const auto power = [](const auto& pair) { return pair[0] * pair[0] + pair[1] * pair[1]; };
    inputPower += rmsRate * (power(dry) - inputPower);
    wetPower += rmsRate * (power(wet) - wetPower);
    // Limit compensation to the available drive range and ignore the noise floor.
    constexpr double maxBoost = 251.188643150958; // +48 dB
    const auto ratio = wetPower > 1.0e-12
        ? std::clamp(std::sqrt(inputPower / wetPower), 0.125, maxBoost) : 1.0;
    compensation += gainRate * (ratio - compensation);
    const auto gain = 1.0 + current.ag * (compensation - 1.0);
    double halfWaveDifference = 0.0;
    if (stereo && current.makeSideMs > 0.0)
    {
        // Independent half-wave saturation of Mid, not an even-harmonics
        // tap. The nonlinear difference creates *new* Side information from
        // the differing positive/negative envelopes. The untreated Mid never
        // enters this branch; only its nonlinear residual does.
        const auto mid = 0.5 * (input[0] + input[1]);
        Transfer sideTransfer {inGain, amount};
        sideTransfer.halfWaveSide = true;
        sideTransfer.harmonicReference = updateHarmonicReference(sideChannel, mid);
        const auto shaped = oversampled(sideChannel, mid, 0, sideTransfer);
        const auto difference = shaped.remainder + shaped.evenHarmonic;
        // Remove the DC generated by half-wave asymmetry independently of
        // the main SAT DC option. No high-passed signal is added to Mid.
        sideChannel.dc += dcRate * (difference - sideChannel.dc);
        halfWaveDifference = current.makeSideMs * (difference - sideChannel.dc);
    }
    std::array<double, 2> mixed {}, sourceMixed {};
    for (size_t i = 0; i < mixed.size(); ++i)
    {
        mixed[i] = dry[i] + current.mix * (gain * wet[i] - dry[i]);
        // Account for dry-to-wet mixing and auto gain. DELTA must remove
        // the H1 source, not merely subtract the unprocessed dry input.
        sourceMixed[i] = dry[i] + current.mix * (gain * sourceGain * dry[i] - dry[i]);
    }

    if (stereo && current.makeSideLr > 0.0 && current.mix > 0.0)
    {
        // Match the input L/R energy ratio while retaining the overall level
        // of the two independently saturated channels.
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            lrInputPower[i] += rmsRate * (dry[i] * dry[i] - lrInputPower[i]);
            lrOutputPower[i] += rmsRate * (mixed[i] * mixed[i] - lrOutputPower[i]);
        }
        const auto totalInput = lrInputPower[0] + lrInputPower[1];
        const auto totalOutput = lrOutputPower[0] + lrOutputPower[1];
        for (size_t i = 0; i < mixed.size(); ++i)
        {
            const auto desiredPower = totalInput > 1.0e-12
                ? totalOutput * lrInputPower[i] / totalInput : 0.0;
            const auto correction = lrOutputPower[i] > 1.0e-12 && desiredPower > 1.0e-12
                ? std::clamp(std::sqrt(desiredPower / lrOutputPower[i]), 0.0625, 4.0) : 1.0;
            lrGain[i] += gainRate * (correction - lrGain[i]);
            mixed[i] *= lrGain[i];
            sourceMixed[i] *= lrGain[i];
        }
    }
    const auto sideOutput = current.mix * gain * halfWaveDifference;
    // Side is added with opposite polarity, so switching MAKE SIDE MS cannot
    // change the Mid: (left + right) / 2 stays exactly at the main SAT output.
    // DELTA is the processed residual without the H1 source, including
    // its contribution through MIX, output gain, AG and L/R compensation.
    left = current.output * (mixed[0] + sideOutput - current.delta * sourceMixed[0]);
    right = current.output * (mixed[1] - sideOutput - current.delta * sourceMixed[1]);
}
}
