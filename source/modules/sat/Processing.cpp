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
    const auto length = size_t(getTurnSamples(rate));
    turnDelay.assign(length, {});
    turnHistory.assign(2 * length + 1, 0.0);
    // Every other tap is zero; the rest are mirrored with opposite signs.
    turnTaps.assign((length + 1) / 2, 0.0);
    for (size_t i = 0; i < turnTaps.size(); ++i)
    {
        const auto k = double(2 * i + 1);
        turnTaps[i] = 2.0 / (std::numbers::pi * k) * (0.54 + 0.46 * std::cos(std::numbers::pi * k / double(length + 1)));
    }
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
    std::fill(turnHistory.begin(), turnHistory.end(), 0.0);
    std::fill(turnDelay.begin(), turnDelay.end(), std::array<double, 3> {});
    turnIndex = turnDelayIndex = 0;
    sideChannel = {};
    oddChannel = {};
    asymmetry = {};
    delayIndex = 0;
    peak = inputPower = wetPower = 0;
    compensation = 1;
    running = false;
    current = target;
}

void Processor::setParameters(const Parameters& p) noexcept
{
    const auto nextStages = size_t(std::clamp(p.oversample, 0, int(kernels.size())));
    const bool active = p.active;
    const bool nextTurning = p.oddDb > 0.0f;
    const bool restart = nextStages != stages || enabled != active || turning != nextTurning;
    turning = nextTurning;
    stages = nextStages;
    enabled = active;
    target.inGain = std::pow(10.0, p.inGainDb / 20.0);
    target.even = p.even * 0.01;
    target.odd = p.odd * 0.01;
    target.evenSolo = p.evenSolo ? 1 : 0;
    target.oddSolo = p.oddSolo ? 1 : 0;
    target.evenCurve = std::clamp(double(p.evenCurve), 0.1, 0.99);
    target.oddCurve = std::clamp(double(p.oddCurve), 0.1, 0.99);
    for (size_t i = 0; i < target.harmonicSolo.size(); ++i)
        target.harmonicSolo[i] = p.harmonicSolo[i] ? 1 : 0;
    for (size_t i = 0; i < target.harmonics.size(); ++i)
    {
        const auto magnitude = p.harmonicsDb[i] <= harmonicOffDb
            ? 0.0 : std::pow(10.0, p.harmonicsDb[i] / 20.0);
        // INV reverses only this harmonic's polarity; use the existing
        // coefficient smoothing so a live 180-degree flip does not click.
        target.harmonics[i] = p.harmonicPhaseInverted[i] ? -magnitude : magnitude;
    }
    if (current.side == 0.0 && target.side == 0.0 && p.sideDb > 0.0f)
        sideChannel = {};
    target.side = p.sideDb;
    if (current.oddSide == 0.0 && target.oddSide == 0.0 && p.oddDb > 0.0f)
        oddChannel = {};
    target.oddSide = p.oddDb;
    target.oddTurn = p.oddTurn ? 1 : 0;
    if (current.asym == 0.0 && target.asym == 0.0 && p.asym > 0.0f)
        asymmetry = {};
    target.asym = p.asym * 0.01;
    target.sideLr = p.sideMid * 0.01;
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
    target.sideBalance = p.sideBalance ? 1 : 0;
    target.asymBalance = p.asymBalance ? 1 : 0;
    target.asymFloor = std::pow(10.0, p.asymFloorDb / 20.0);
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
    step(current.evenSolo, target.evenSolo);
    step(current.oddSolo, target.oddSolo);
    step(current.evenCurve, target.evenCurve);
    step(current.oddCurve, target.oddCurve);
    for (size_t i = 0; i < current.harmonicSolo.size(); ++i)
        step(current.harmonicSolo[i], target.harmonicSolo[i]);
    for (size_t i = 0; i < current.harmonics.size(); ++i)
        step(current.harmonics[i], target.harmonics[i]);
    step(current.side, target.side);
    step(current.oddSide, target.oddSide);
    step(current.oddTurn, target.oddTurn);
    step(current.asym, target.asym);
    step(current.sideLr, target.sideLr);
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
    step(current.sideBalance, target.sideBalance);
    step(current.asymBalance, target.asymBalance);
    step(current.asymFloor, target.asymFloor);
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

// BIAS is in dB; exp() works in nepers.
static constexpr double nepersPerDb = 0.11512925464970228; // ln(10) / 20

Processor::ShapedSample Processor::residual(double input, double inGain, double amount, bool evenOnly,
                                            double harmonicReference) const noexcept
{
    // Negative IN GAIN attenuates the signal feeding H2-H8. The H1 source
    // stays at its user-set level, as before. Leave the 0..+48 dB harmonic
    // response unchanged so existing SAT settings retain their sound.
    const auto harmonicInputGain = std::min(1.0, inGain);
    const auto x = std::clamp(input * harmonicInputGain, -1.0, 1.0);
    const auto effectiveReference = harmonicReference * harmonicInputGain;
    const auto a2 = effectiveReference * effectiveReference;
    const auto& h = current.harmonics;
    const auto solo = current.solo();

    // Recurrence for amplitude-aware Chebyshev polynomials Pn = A^n Tn(x/A):
    // P0=1, P1=x, Pn=2*x*P(n-1)-A^2*P(n-2).
    // For a stable sine of peak A, Hn produces order n with amplitude A^n.
    // This avoids the large lower-order leakage from fixed full-scale Tn(x)
    // at sub-full-scale levels. Musical multi-tone signals still intermodulate.
    // H1 is the separate, latency-aligned source of the wet path; only H2-H8
    // are generated here, so the input fundamental is never added twice.
    double harmonicEven = 0.0;
    double harmonicOdd = 0.0;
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
        const auto level = h[index] * (1.0 - solo + current.harmonicSolo[index]);
        if ((index & 1u) != 0u) harmonicEven += level * (pNext - zeroNext);
        else harmonicOdd += level * pNext;
        pPrevious = pCurrent;
        pCurrent = pNext;
        zeroPrevious = zeroCurrent;
        zeroCurrent = zeroNext;
    }
    // Keep the rational shape fixed; `driven` is the sample it is applied to.
    const auto shape = [](double driven, double a)
    {
        const auto shapeSquared = a * a;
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
        return std::array<double, 2> { evenPart, oddPart };
    };

    // IN GAIN: its own saturation, independent of EVEN and ODD. Only the
    // symmetric part of the curve: both half-waves are treated alike, so IN
    // GAIN adds odd harmonics and never leaves one side of MAKE SIDE LR with
    // taller peaks. Even harmonics come from EVEN.
    double driveResidual = 0.0;
    if (inGain > 1.0)
    {
        // Drive the shape with actual input gain. The inverse gain returns
        // the residual to the original signal scale.
        const auto parts = shape(input * inGain, 0.8);
        const auto driveBlend = amount * (1.0 - 1.0 / inGain) / inGain;
        driveResidual = evenOnly ? 0.0 : driveBlend * parts[1];
    }

    // EVEN and ODD: the same curve on the sample itself, without IN GAIN.
    double added = 0.0;
    if (current.even > 0.0 || current.odd > 0.0)
    {
        // CURVE changes the character, not the amount: each part is brought
        // back to the size it has at 0.8.
        const auto evenPart = shape(input, current.evenCurve)[0] * (0.8 / current.evenCurve);
        const auto oddPart = shape(input, current.oddCurve)[1]
            * (0.64 / (current.oddCurve * current.oddCurve));
        added = amount * (current.even * (1.0 - solo + current.evenSolo) * evenPart
                          + (evenOnly ? 0.0 : current.odd * (1.0 - solo + current.oddSolo) * oddPart));
    }
    // IMPACT scales the saturation and both harmonic branches equally.
    // Under SOLO everything but the soloed knobs' additions is left out.
    return {amount * (evenOnly ? 0.0 : harmonicOdd) + (1.0 - solo) * driveResidual + added,
            amount * harmonicEven};
}

Processor::ShapedSample Processor::oversampled(Channel& channel, double input, size_t level,
                                                const Transfer& transfer) const noexcept
{
    if (level == stages)
    {
        if (transfer.rectify)
            return {0.0, 0.0, std::abs(input)};
        if (transfer.sideOnly)
        {
            // SIDE MS: the Mid goes through the bend twice, once as it is and
            // once flipped before and after. Half of what differs between the
            // two passes is the Side, taken against their own sum: left over
            // right then follows BIAS in dB, and the Side never outgrows the
            // Mid. The Mid itself stays out of this path.
            const auto driven = input * transfer.inGain;
            // ODD bends by how loud the sample is, whichever its sign.
            const auto bend = (transfer.oddOnly ? std::abs(driven) : driven) / (1.0 + std::abs(driven));
            const auto difference = input * std::tanh(nepersPerDb * transfer.amount * transfer.side * (bend - transfer.sideCentre));
            return {0.0, 0.0, difference};
        }
        auto shaped = residual(input, transfer.inGain, transfer.amount,
                               transfer.evenOnly, transfer.harmonicReference);
        if (transfer.side != 0.0)
        {
            // SIDE LR: a level-dependent gain, exp(+x) on one channel
            // and exp(-x) on the other. In dB the two move by exactly the same
            // amount above and below the sound without it, and quiet signals
            // are left alone.
            const auto driven = input * transfer.inGain;
            const auto bend = driven / (1.0 + std::abs(driven));
            const auto gain = std::exp(nepersPerDb * transfer.amount * transfer.side * (bend - transfer.sideCentre));
            shaped.side = (transfer.sourceGain * input + shaped.remainder + shaped.evenHarmonic)
                * (gain - 1.0);
        }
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
    state.sideEven[index] = even.side;
    const auto odd = oversampled(channel, kernel.filter(state.input, index), level + 1, transfer);
    // Decimate both streams with identical latency and filters.
    const auto output = ShapedSample {
        0.5 * (state.even[delayed] + kernel.filter(state.odd, index - 1)),
        0.5 * (state.evenHarmonicEven[delayed]
               + kernel.filter(state.evenHarmonicOdd, index - 1)),
        0.5 * (state.sideEven[delayed] + kernel.filter(state.sideOdd, index - 1))
    };
    state.odd[index] = odd.remainder;
    state.evenHarmonicOdd[index] = odd.evenHarmonic;
    state.sideOdd[index] = odd.side;
    state.index = (index + 1) & 31;
    return output;
}

double Processor::turn(double input, double amount) noexcept
{
    const auto size = turnHistory.size();
    const auto centre = turnDelay.size();
    turnHistory[turnIndex] = input;
    const auto at = [this, size](size_t age) { return turnHistory[(turnIndex + size - age) % size]; };
    double output = 0.0;
    for (size_t i = 0; i < turnTaps.size(); ++i)
    {
        const auto k = 2 * i + 1;
        output += turnTaps[i] * (at(centre + k) - at(centre - k));
    }
    const auto straight = at(centre);
    output = straight + amount * (output - straight);
    if (++turnIndex >= size) turnIndex = 0;
    return output;
}

double Processor::asymSide(double mid, double delayedMid) noexcept
{
    const auto floor = current.asymFloor;
    auto& a = asymmetry;
    // A half-wave ends once the signal is past FLOOR on the other side of zero.
    if (mid * a.sign < 0.0 && std::abs(mid) > floor)
    {
        (a.sign > 0 ? a.upper : a.lower) = a.running;
        a.sign = -a.sign;
        a.running = 0;
    }
    a.running = std::max(a.running, mid * a.sign);
    const auto sum = a.upper + a.lower;
    a.difference += rmsRate * ((sum > floor ? (a.upper - a.lower) / sum : 0.0) - a.difference);

    // The new content: both halves turned the same way, which follows the
    // input level, so the Side keeps its ratio to the Mid at any level.
    Transfer transfer {1.0, 1.0};
    transfer.rectify = true;
    const auto rectified = oversampled(a.channel, mid, 0, transfer).side;
    a.channel.dc += dcRate * (rectified - a.channel.dc);
    const auto side = a.difference * (rectified - a.channel.dc);

    // Whatever part of it copies the Mid would only pan the sound.
    a.midMean += rmsRate * (delayedMid - a.midMean);
    a.sideMean += rmsRate * (side - a.sideMean);
    a.midPower += rmsRate * (delayedMid * delayedMid - a.midPower);
    a.product += rmsRate * (delayedMid * side - a.product);
    const auto variance = a.midPower - a.midMean * a.midMean;
    const auto lean = variance > 1.0e-10
        ? std::clamp((a.product - a.midMean * a.sideMean) / variance, -1.0, 1.0) : 0.0;
    return side - current.asymBalance * lean * delayedMid;
}

void Processor::process(double& left, double& right, bool stereo) noexcept
{
    running = true;
    smooth();
    const auto delay = size_t(latency[stages]); // the oversampler's own, without the ODD turn
    const std::array<double, 2> input {left, right};
    std::array<double, 2> dry {}, wet {};
    const auto inputPeak = std::max(std::abs(left), std::abs(right));
    if (inputPeak >= peak)
        peak += current.dynamicsAttackCoeff * (inputPeak - peak);
    else
        peak = std::max(inputPeak, peak * current.dynamicsReleaseCoeff);
    // KNEE is the 10%-to-90% width in dB, centered on THRESH at 50%.
    double loudness;
    if (current.dynamicsKneeDb < 0.01)
        loudness = peak > current.dynamicsSensitivity ? 1.0
                 : peak < current.dynamicsSensitivity ? 0.0 : 0.5;
    else
    {
        // Working with a ratio <= 1 avoids overflow at narrow knees.
        const auto ratio = peak / current.dynamicsSensitivity;
        const auto slope = double(dynamicsSigmoidWidthDb) / current.dynamicsKneeDb;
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
        const auto lr = stereo && current.side > 0.0 && current.sideLr > 0.0;
        if (lr)
        {
            // The share is the share of BIAS in dB, so both channels move by equal amounts.
            const auto shift = current.side;
            transfer.side = i == 0 ? shift : -shift;
            transfer.sourceGain = sourceGain;
            // A lopsided signal spends more of its energy on one side of the
            // bend, which would leave one channel louder. The bend is centred
            // where raising and lowering give the same power.
            const auto depth = nepersPerDb * amount * shift;
            if (depth > 1.0e-9)
            {
                const auto raised = channel.sideRaised - channel.sideRaisedMean * channel.sideRaisedMean;
                const auto lowered = channel.sideLowered - channel.sideLoweredMean * channel.sideLoweredMean;
                transfer.sideCentre = std::log((std::max(0.0, raised) + 1.0e-9)
                                               / (std::max(0.0, lowered) + 1.0e-9)) / (4.0 * depth)
                    * current.sideBalance;
            }
        }
        const auto shaped = oversampled(channel, input[i], 0, transfer);
        channel.evenHarmonicDc += evenHarmonicDcRate
            * (shaped.evenHarmonic - channel.evenHarmonicDc);
        const auto added = shaped.remainder + shaped.evenHarmonic - channel.evenHarmonicDc;
        channel.dc += dcRate * (added - channel.dc);
        // The two sides push their channels to opposite DC offsets, so that
        // is removed even with DC switched off.
        channel.sideDc += dcRate * (shaped.side - channel.sideDc);
        if (lr)
        {
            const auto driven = dry[i] * inGain;
            const auto bent = 2.0 * nepersPerDb * amount * current.side * driven / (1.0 + std::abs(driven));
            const auto main = sourceGain * dry[i] + added;
            const auto raised = main * std::exp(0.5 * bent);
            const auto lowered = main * std::exp(-0.5 * bent);
            channel.sideRaised += rmsRate * (raised * raised - channel.sideRaised);
            channel.sideLowered += rmsRate * (lowered * lowered - channel.sideLowered);
            channel.sideRaisedMean += rmsRate * (raised - channel.sideRaisedMean);
            channel.sideLoweredMean += rmsRate * (lowered - channel.sideLoweredMean);
        }
        wet[i] = sourceGain * dry[i] + (added - current.dc * channel.dc) + current.sideLr * (shaped.side - channel.sideDc);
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
    double msSide = 0.0;
    if (stereo && current.side > 0.0 && current.sideLr < 1.0)
    {
        const auto mid = 0.5 * (input[0] + input[1]);
        Transfer sideTransfer {inGain, amount};
        sideTransfer.sideOnly = true;
        sideTransfer.side = current.side;
        // A lopsided signal makes the Side lean with or against the Mid, and
        // one channel comes out louder. The centre of the bend is moved until
        // the two are unrelated.
        const auto depth = nepersPerDb * amount * sideTransfer.side;
        if (depth > 1.0e-9)
        {
            auto& s = sideChannel;
            s.midMean += rmsRate * (mid - s.midMean);
            s.midPower += rmsRate * (mid * mid - s.midPower);
            const auto variance = s.midPower - s.midMean * s.midMean;
            if (variance > 1.0e-10)
            {
                const auto driven = mid * inGain;
                const auto trial = mid * std::tanh(depth * (driven / (1.0 + std::abs(driven)) - s.midCentre));
                s.midCentre = std::clamp(s.midCentre + rmsRate * (mid - s.midMean) * trial / (variance * depth),
                                         -1.0, 1.0);
            }
            sideTransfer.sideCentre = s.midCentre * current.sideBalance;
        }
        const auto shaped = oversampled(sideChannel, mid, 0, sideTransfer);
        // The difference of the passes carries a DC offset of its own.
        sideChannel.dc += dcRate * (shaped.side - sideChannel.dc);
        msSide = (1.0 - current.sideLr) * (shaped.side - sideChannel.dc);
    }
    // ODD: the same two passes with a bend that is equal for plus and minus,
    // which makes odd harmonics. Its centre is always moved until the Side is
    // unrelated to the Mid: without that it would only pan the sound.
    double oddSide = 0.0;
    if (stereo && current.oddSide > 0.0)
    {
        const auto mid = 0.5 * (input[0] + input[1]);
        Transfer oddTransfer {inGain, amount};
        oddTransfer.sideOnly = true;
        oddTransfer.oddOnly = true;
        oddTransfer.side = current.oddSide;
        const auto depth = nepersPerDb * amount * current.oddSide;
        auto& s = oddChannel;
        s.midMean += rmsRate * (mid - s.midMean);
        s.midPower += rmsRate * (mid * mid - s.midPower);
        const auto variance = s.midPower - s.midMean * s.midMean;
        if (depth > 1.0e-9 && variance > 1.0e-10)
        {
            const auto driven = std::abs(mid * inGain);
            const auto trial = mid * std::tanh(depth * (driven / (1.0 + driven) - s.midCentre));
            s.midCentre = std::clamp(s.midCentre + rmsRate * (mid - s.midMean) * trial / (variance * depth),
                                     -1.0, 1.0);
        }
        oddTransfer.sideCentre = s.midCentre;
        const auto shaped = oversampled(oddChannel, mid, 0, oddTransfer);
        oddChannel.dc += dcRate * (shaped.side - oddChannel.dc);
        oddSide = shaped.side - oddChannel.dc;
    }
    double halfWaves = 0.0;
    if (stereo && current.asym > 0.0)
        halfWaves = current.asym * asymSide(0.5 * (input[0] + input[1]), 0.5 * (dry[0] + dry[1]));
    std::array<double, 2> mixed {}, sourceMixed {};
    for (size_t i = 0; i < mixed.size(); ++i)
    {
        mixed[i] = dry[i] + current.mix * (gain * wet[i] - dry[i]);
        // Account for dry-to-wet mixing and auto gain. DELTA must remove
        // the H1 source, not merely subtract the unprocessed dry input.
        sourceMixed[i] = dry[i] + current.mix * (gain * sourceGain * dry[i] - dry[i]);
    }

    auto sideOutput = current.mix * gain * (msSide + halfWaves);
    // DELTA is the processed residual without the H1 source, including
    // its contribution through MIX, output gain and AG.
    // SOLO also takes the source away, as DELTA does.
    const auto delta = std::max(current.delta, current.solo());
    std::array<double, 2> main {mixed[0] - delta * sourceMixed[0],
                                mixed[1] - delta * sourceMixed[1]};
    if (turning && !turnDelay.empty())
    {
        auto& held = turnDelay[turnDelayIndex];
        const std::array<double, 3> now {main[0], main[1], sideOutput};
        main = {held[0], held[1]};
        sideOutput = held[2] + current.mix * gain * turn(oddSide, current.oddTurn);
        held = now;
        if (++turnDelayIndex >= turnDelay.size()) turnDelayIndex = 0;
    }
    // Side is added with opposite polarity, so (left + right) / 2 keeps the
    // level of the main SAT output.
    left = current.output * (main[0] + sideOutput);
    right = current.output * (main[1] - sideOutput);
}
}
