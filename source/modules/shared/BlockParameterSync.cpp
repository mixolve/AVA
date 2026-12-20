#include "BlockChainProcessor.h"

#include "../../crossover/ParameterAccess.h"

#include <algorithm>

namespace
{
using ava::modules::chain::parameters::numParameterSlots;
using ava::modules::chain::parameters::parameterSpecs;
using ava::modules::chain::parameters::toIndex;
using ava::modules::chain::parameters::ParameterSlot;
}

void BlockChainProcessor::cacheParameterPointers()
{
    static_assert(numParameterSlots == parameterSpecs.size());
    ava::crossover::parameters::cacheRangeParameterPointers(valueTreeState,
                                                            rawRangeParameters,
                                                            parameterSpecs);
    for (size_t range = 0; range < numRanges; ++range)
    {
        auto& link = delayLinks[range];
        for (size_t side = 0; side < 2; ++side)
        {
            const auto slot = side == 0 ? ParameterSlot::leftDelay : ParameterSlot::rightDelay;
            link.parameters[side] = valueTreeState.getParameter(ava::crossover::parameters::makeRangeParameterId(
                range, parameterSpecs[toIndex(slot)].suffix));
        }
    }
    resetDelayLinkReference();
}

void BlockChainProcessor::resetDelayLinkReference() noexcept
{
    for (size_t range = 0; range < numRanges; ++range)
    {
        auto& previous = delayLinks[range].previous;
        previous[0].store(rawRangeParameters[range][toIndex(ParameterSlot::leftDelay)]->load());
        previous[1].store(rawRangeParameters[range][toIndex(ParameterSlot::rightDelay)]->load());
    }
}

ava::modules::chain::dsp::DspCore::Parameters BlockChainProcessor::readCrossoverRangeParameters(const size_t rangeIndex) const
{
    const auto loadFloat = [this, rangeIndex] (const ParameterSlot slot)
    {
        if (const auto* value = rawRangeParameters[rangeIndex][toIndex(slot)])
            return value->load();

        jassertfalse;
        return parameterSpecs[toIndex(slot)].defaultValue;
    };
    const auto loadBool = [&loadFloat] (const ParameterSlot slot)
    {
        return loadFloat(slot) >= 0.5f;
    };

    ava::modules::chain::dsp::DspCore::Parameters parameters;
    parameters.gainOrder = getGainOrder(rangeIndex);
    parameters.listen.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[0]);
    parameters.listen.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[0]);
    parameters.gain.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[1]);
    parameters.gain.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[1]);
    parameters.delay.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[2]);
    parameters.delay.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[2]);
    parameters.phase.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[3]);
    parameters.phase.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[3]);
    parameters.panorama.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[4]);
    parameters.panorama.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[4]);
    parameters.shear.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[5]);
    parameters.shear.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[5]);
    parameters.msb.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[6]);
    parameters.msb.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[6]);
    parameters.ortho.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[7]);
    parameters.ortho.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[7]);
    parameters.rect.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[8]);
    parameters.rect.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[8]);
    parameters.comb.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[9]);
    parameters.comb.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[9]);
    parameters.shift.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[10]);
    parameters.shift.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[10]);
    parameters.varispeed.hidden = loadBool(ava::modules::chain::parameters::blockHiddenSlots[11]);
    parameters.varispeed.bypassed = loadBool(ava::modules::chain::parameters::blockBypassSlots[11]);
    for(size_t i=0;i<parameters.gain.gainBypass.size();++i)
        parameters.gain.gainBypass[i]=loadBool(ava::modules::chain::parameters::gainBypassSlots[i]);
    parameters.comb.combCountBypass = loadBool(ParameterSlot::combCountBypass);
    parameters.gain.gainMid = loadFloat(ParameterSlot::gainMid);
    parameters.gain.gainMidMute = loadBool(ParameterSlot::gainMidMute);
    parameters.gain.gainSide = loadFloat(ParameterSlot::gainSide);
    parameters.gain.gainSideMute = loadBool(ParameterSlot::gainSideMute);
    parameters.gain.gainL = loadFloat(ParameterSlot::gainL);
    parameters.gain.gainLMute = loadBool(ParameterSlot::gainLMute);
    parameters.gain.gainR = loadFloat(ParameterSlot::gainR);
    parameters.gain.gainRMute = loadBool(ParameterSlot::gainRMute);
    parameters.gain.gainLr = loadFloat(ParameterSlot::gainLr);
    parameters.gain.gainLrMute = loadBool(ParameterSlot::gainLrMute);
    parameters.rect.halfPositive = loadBool(ParameterSlot::halfPositive);
    parameters.rect.halfNegative = loadBool(ParameterSlot::halfNegative);
    parameters.rect.fullPositive = loadBool(ParameterSlot::fullPositive);
    parameters.rect.fullNegative = loadBool(ParameterSlot::fullNegative);
    parameters.panorama.left = loadFloat(ParameterSlot::left);
    parameters.panorama.right = loadFloat(ParameterSlot::right);
    parameters.panorama.law = loadFloat(ParameterSlot::law);
    parameters.shear.impact = loadFloat(ParameterSlot::impact);
    parameters.shear.impactToRight = loadBool(ParameterSlot::impactDirection);
    parameters.msb.mid = loadFloat(ParameterSlot::mid);
    parameters.msb.side = loadFloat(ParameterSlot::side);
    parameters.ortho.degree = loadFloat(ParameterSlot::degree);
    parameters.ortho.flipRight = loadBool(ParameterSlot::flipRight);
    parameters.listen.listenLc = loadBool(ParameterSlot::listenLc);
    parameters.listen.listenRc = loadBool(ParameterSlot::listenRc);
    parameters.listen.listenMc = loadBool(ParameterSlot::listenMc);
    parameters.listen.listenSc = loadBool(ParameterSlot::listenSc);
    parameters.listen.listenLl = loadBool(ParameterSlot::listenLl);
    parameters.listen.listenRr = loadBool(ParameterSlot::listenRr);
    parameters.listen.listenMsPlus3 = loadBool(ParameterSlot::listenMsPlus3);
    parameters.listen.listenSs = loadBool(ParameterSlot::listenSs);
    parameters.delay.stereoDelayMs = loadFloat(ParameterSlot::stereoDelay);
    parameters.delay.leftDelayMs = loadFloat(ParameterSlot::leftDelay);
    parameters.delay.rightDelayMs = loadFloat(ParameterSlot::rightDelay);
    parameters.phase.stereoPhase = loadFloat(ParameterSlot::stereoPhase);
    parameters.phase.leftPhase = loadFloat(ParameterSlot::leftPhase);
    parameters.phase.rightPhase = loadFloat(ParameterSlot::rightPhase);
    parameters.comb.combCount = juce::roundToInt(loadFloat(ParameterSlot::combCount));
    parameters.comb.combShift = loadFloat(ParameterSlot::combShift);
    parameters.comb.combShiftBypass = loadBool(ParameterSlot::combShiftBypass);
    parameters.comb.combMix = loadFloat(ParameterSlot::combMix);
    parameters.shift.shiftPitch = loadFloat(ParameterSlot::shiftPitch);
    parameters.shift.shiftFrequency = loadFloat(ParameterSlot::shiftFrequency);
    parameters.shift.shiftOptions.soloOrig = loadBool(ParameterSlot::shiftSoloOrig);
    parameters.shift.shiftOptions.soloPitched = loadBool(ParameterSlot::shiftSoloPitched);
    parameters.shift.shiftOptions.window = juce::roundToInt(loadFloat(ParameterSlot::shiftWindow));
    parameters.shift.shiftOptions.pitchMode = juce::roundToInt(loadFloat(ParameterSlot::shiftPitchMode));
    parameters.shift.shiftOptions.detector = juce::roundToInt(loadFloat(ParameterSlot::shiftDetector));
    parameters.shift.shiftOptions.transients = juce::roundToInt(loadFloat(ParameterSlot::shiftTransients));
    parameters.shift.shiftOptions.independentPhase = loadBool(ParameterSlot::shiftIndependentPhase);
    constexpr std::array<int, 5> shiftOrders {1, 2, 4, 6, 8};
    parameters.shift.shiftOptions.order = shiftOrders[size_t(juce::jlimit(0, 4, juce::roundToInt(loadFloat(ParameterSlot::shiftOrder))))];
    parameters.shift.shiftOptions.q = loadFloat(ParameterSlot::shiftQ);
    parameters.shift.shiftOptions.origGainDb = loadFloat(ParameterSlot::shiftGainOrig);
    parameters.shift.shiftOptions.pitchedGainDb = loadFloat(ParameterSlot::shiftGainPitched);
    parameters.shift.shiftOptions.origGainBypassed = loadBool(ParameterSlot::shiftGainOrigBypass);
    parameters.shift.shiftOptions.pitchedGainBypassed = loadBool(ParameterSlot::shiftGainPitchedBypass);

    parameters.varispeed.varispeed.rate = loadFloat(ParameterSlot::varispeedRate);
    parameters.varispeed.varispeed.thresholdDb = loadFloat(ParameterSlot::varispeedThreshold);
    parameters.varispeed.varispeed.retriggerMs = loadFloat(ParameterSlot::varispeedRetrigger);
    parameters.varispeed.varispeed.crossfadeMs = loadFloat(ParameterSlot::varispeedCrossfade);
    parameters.varispeed.varispeed.preservePitch = loadBool(ParameterSlot::varispeedPreserve);
    parameters.varispeed.varispeed.quality = juce::roundToInt(loadFloat(ParameterSlot::varispeedQuality));

    parameters.sibil.hidden=loadBool(ParameterSlot::sibilHidden);
    parameters.sibil.bypassed=loadBool(ParameterSlot::sibilBypass);
    parameters.sibil.soloS=loadBool(ParameterSlot::sibilSoloS);
    parameters.sibil.soloTonal=loadBool(ParameterSlot::sibilSoloTonal);
    parameters.sibil.level=loadFloat(ParameterSlot::sibilDetectorLevel);
    parameters.sibil.sensitivity=loadFloat(ParameterSlot::sibilSensitivity);
    parameters.sibil.noise=loadFloat(ParameterSlot::sibilNoise);
    parameters.sibil.fade=loadFloat(ParameterSlot::sibilFade);
    parameters.sibil.lookaheadMs=loadFloat(ParameterSlot::sibilLookahead);
    parameters.sibil.holdMs=loadFloat(ParameterSlot::sibilHold);
    parameters.sibil.gainS=loadFloat(ParameterSlot::sibilGainS);
    parameters.sibil.gainTonal=loadFloat(ParameterSlot::sibilGainTonal);

    auto& declick = parameters.declick;
    declick.hidden = loadBool(ParameterSlot::dclHidden);
    declick.bypassed = loadBool(ParameterSlot::dclBypass);
    declick.sensitivity = loadFloat(ParameterSlot::dclSensitivity);
    declick.maxWidthMs = loadFloat(ParameterSlot::dclMaxWidth);
    declick.delta = loadBool(ParameterSlot::dclDelta);

    auto& sat = parameters.sat;
    sat.hidden = loadBool(ParameterSlot::satHidden);
    sat.bypassed = loadBool(ParameterSlot::satBypass);
    // A bypassed setting plays at its neutral value; the stored one is kept.
    const auto bypassable = [&](ParameterSlot slot, ParameterSlot bypass, float neutral)
    {
        return loadBool(bypass) ? neutral : loadFloat(slot);
    };
    sat.inGainDb = loadFloat(ParameterSlot::satInGain);
    sat.even = bypassable(ParameterSlot::satEven, ParameterSlot::satEvenBypass, 0.0f);
    sat.odd = bypassable(ParameterSlot::satOdd, ParameterSlot::satOddBypass, 0.0f);
    sat.harmonicsDb = { bypassable(ParameterSlot::satH1, ParameterSlot::satH1Bypass, 0.0f),
                        bypassable(ParameterSlot::satH2, ParameterSlot::satH2Bypass, ava::modules::sat::harmonicOffDb),
                        bypassable(ParameterSlot::satH3, ParameterSlot::satH3Bypass, ava::modules::sat::harmonicOffDb),
                        bypassable(ParameterSlot::satH4, ParameterSlot::satH4Bypass, ava::modules::sat::harmonicOffDb),
                        bypassable(ParameterSlot::satH5, ParameterSlot::satH5Bypass, ava::modules::sat::harmonicOffDb),
                        bypassable(ParameterSlot::satH6, ParameterSlot::satH6Bypass, ava::modules::sat::harmonicOffDb),
                        bypassable(ParameterSlot::satH7, ParameterSlot::satH7Bypass, ava::modules::sat::harmonicOffDb),
                        bypassable(ParameterSlot::satH8, ParameterSlot::satH8Bypass, ava::modules::sat::harmonicOffDb) };
    sat.harmonicPhaseInverted = { loadBool(ParameterSlot::satH1Phase), loadBool(ParameterSlot::satH2Phase),
                                  loadBool(ParameterSlot::satH3Phase), loadBool(ParameterSlot::satH4Phase),
                                  loadBool(ParameterSlot::satH5Phase), loadBool(ParameterSlot::satH6Phase),
                                  loadBool(ParameterSlot::satH7Phase), loadBool(ParameterSlot::satH8Phase) };
    sat.makeSideLr = bypassable(ParameterSlot::satMakeSideLr, ParameterSlot::satMakeSideLrBypass, 0.0f);
    sat.makeSideLrBias = loadFloat(ParameterSlot::satSideLrBias);
    sat.makeSideMsDriveDb = loadFloat(ParameterSlot::satSideMsDrive);
    sat.makeSideMs = bypassable(ParameterSlot::satMakeSideMs, ParameterSlot::satMakeSideMsBypass, 0.0f);
    sat.dynamics = bypassable(ParameterSlot::satDynamics, ParameterSlot::satDynamicsBypass, 0.0f);
    sat.dynamicsAttackMs = loadFloat(ParameterSlot::satDynamicsAttack);
    sat.dynamicsReleaseMs = loadFloat(ParameterSlot::satDynamicsRelease);
    sat.dynamicsSensitivityDb = loadFloat(ParameterSlot::satDynamicsSensitivity);
    sat.dynamicsKneeDb = loadFloat(ParameterSlot::satDynamicsKnee);
    sat.mix = loadFloat(ParameterSlot::satMix);
    sat.outputDb = loadFloat(ParameterSlot::satOutput);
    sat.oversample = juce::roundToInt(bypassable(ParameterSlot::satOversample, ParameterSlot::satOversampleBypass, 0.0f));
    sat.delta = loadBool(ParameterSlot::satDelta);
    sat.dc = loadBool(ParameterSlot::satDc);
    sat.autoGain = loadBool(ParameterSlot::satAutoGain);
    return parameters;
}

bool BlockChainProcessor::syncParameters(const bool force)
{
    return ava::crossover::parameters::syncRangeParameters(
        parametersDirty,
        force,
        currentRangeParameters,
        [this] (const size_t rangeIndex) { return readCrossoverRangeParameters(rangeIndex); },
        processorBank);
}
