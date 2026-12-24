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
    using Id = ava::modules::chain::blocks::Id;
    const auto active = [this, rangeIndex](Id block)
    {
        return (activeBlocks[rangeIndex] & (1u << static_cast<unsigned>(block))) != 0;
    };
    parameters.listen.active = active(Id::listen);
    parameters.gain.active = active(Id::gain);
    parameters.delay.active = active(Id::delay);
    parameters.phase.active = active(Id::phase);
    parameters.panorama.active = active(Id::panorama);
    parameters.shear.active = active(Id::shear);
    parameters.msbal.active = active(Id::balance);
    parameters.ortho.active = active(Id::ortho);
    parameters.rect.active = active(Id::rect);
    parameters.comb.active = active(Id::comb);
    parameters.shift.active = active(Id::shift);
    parameters.varispeed.active = active(Id::varispeed);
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
    parameters.shear.impact = loadBool(ParameterSlot::impactBypass) ? 0.0f : loadFloat(ParameterSlot::impact);
    parameters.shear.impactToRight = loadBool(ParameterSlot::impactDirection);
    parameters.msbal.mid = loadBool(ParameterSlot::midBypass) ? 0.0f : loadFloat(ParameterSlot::mid);
    parameters.msbal.side = loadBool(ParameterSlot::sideBypass) ? 0.0f : loadFloat(ParameterSlot::side);
    parameters.ortho.degree = loadBool(ParameterSlot::degreeBypass) ? 0.0f : loadFloat(ParameterSlot::degree);
    parameters.ortho.flipRight = loadBool(ParameterSlot::flipRight);
    parameters.listen.listenLc = loadBool(ParameterSlot::listenLc);
    parameters.listen.listenRc = loadBool(ParameterSlot::listenRc);
    parameters.listen.listenMc = loadBool(ParameterSlot::listenMc);
    parameters.listen.listenSc = loadBool(ParameterSlot::listenSc);
    parameters.listen.listenLl = loadBool(ParameterSlot::listenLl);
    parameters.listen.listenRr = loadBool(ParameterSlot::listenRr);
    parameters.listen.listenMsPlus3 = loadBool(ParameterSlot::listenMsPlus3);
    parameters.listen.listenSs = loadBool(ParameterSlot::listenSs);
    parameters.delay.stereoDelayMs = loadBool(ParameterSlot::stereoDelayBypass) ? 0.0f : loadFloat(ParameterSlot::stereoDelay);
    parameters.delay.leftDelayMs = loadBool(ParameterSlot::leftDelayBypass) ? 0.0f : loadFloat(ParameterSlot::leftDelay);
    parameters.delay.rightDelayMs = loadBool(ParameterSlot::rightDelayBypass) ? 0.0f : loadFloat(ParameterSlot::rightDelay);
    parameters.phase.stereoPhase = loadBool(ParameterSlot::stereoPhaseBypass) ? 0.0f : loadFloat(ParameterSlot::stereoPhase);
    parameters.phase.leftPhase = loadBool(ParameterSlot::leftPhaseBypass) ? 0.0f : loadFloat(ParameterSlot::leftPhase);
    parameters.phase.rightPhase = loadBool(ParameterSlot::rightPhaseBypass) ? 0.0f : loadFloat(ParameterSlot::rightPhase);
    parameters.comb.combCount = juce::roundToInt(loadFloat(ParameterSlot::combCount));
    parameters.comb.combShift = loadFloat(ParameterSlot::combShift);
    parameters.comb.combShiftBypass = loadBool(ParameterSlot::combShiftBypass);
    parameters.comb.combMix = loadFloat(ParameterSlot::combMix);
    parameters.shift.shiftPitch = loadBool(ParameterSlot::shiftPitchBypass) ? 0.0f : loadFloat(ParameterSlot::shiftPitch);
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
    parameters.shift.shiftOptions.q = loadBool(ParameterSlot::shiftQBypass) ? 0.0f : loadFloat(ParameterSlot::shiftQ);
    parameters.shift.shiftOptions.origGainDb = loadFloat(ParameterSlot::shiftGainOrig);
    parameters.shift.shiftOptions.pitchedGainDb = loadFloat(ParameterSlot::shiftGainPitched);
    parameters.shift.shiftOptions.origGainBypassed = loadBool(ParameterSlot::shiftGainOrigBypass);
    parameters.shift.shiftOptions.pitchedGainBypassed = loadBool(ParameterSlot::shiftGainPitchedBypass);

    parameters.varispeed.varispeed.rate = loadBool(ParameterSlot::varispeedRateBypass) ? 1.0f : loadFloat(ParameterSlot::varispeedRate);
    parameters.varispeed.varispeed.thresholdDb = loadFloat(ParameterSlot::varispeedThreshold);
    parameters.varispeed.varispeed.retriggerMs = loadFloat(ParameterSlot::varispeedRetrigger);
    parameters.varispeed.varispeed.crossfadeMs = loadFloat(ParameterSlot::varispeedCrossfade);
    parameters.varispeed.varispeed.preservePitch = loadBool(ParameterSlot::varispeedPreserve);
    parameters.varispeed.varispeed.quality = juce::roundToInt(loadFloat(ParameterSlot::varispeedQuality));

    parameters.sibil.active = active(Id::sibil);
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
    declick.active = active(Id::declick);
    declick.sensitivity = loadFloat(ParameterSlot::dclSensitivity);
    declick.maxWidthMs = loadFloat(ParameterSlot::dclMaxWidth);
    declick.delta = loadBool(ParameterSlot::dclDelta);

    auto& lcr = parameters.lcr;
    lcr.active = active(Id::lcr);
    lcr.method = juce::roundToInt(loadFloat(ParameterSlot::lcrMethod));
    lcr.window = juce::roundToInt(loadFloat(ParameterSlot::lcrWindow));
    lcr.overlap = juce::roundToInt(loadFloat(ParameterSlot::lcrOverlap));
    lcr.smoothMs = loadFloat(ParameterSlot::lcrSmooth);
    lcr.maskSmoothMs = loadFloat(ParameterSlot::lcrMaskSmooth);
    lcr.centerDb = loadBool(ParameterSlot::lcrCenterBypass) ? 0.0f : loadFloat(ParameterSlot::lcrCenter);
    lcr.centerMute = loadBool(ParameterSlot::lcrCenterMute);
    lcr.sidesDb = loadBool(ParameterSlot::lcrSidesBypass) ? 0.0f : loadFloat(ParameterSlot::lcrSides);
    lcr.leftDb = loadBool(ParameterSlot::lcrLeftBypass) ? 0.0f : loadFloat(ParameterSlot::lcrLeft);
    lcr.rightDb = loadBool(ParameterSlot::lcrRightBypass) ? 0.0f : loadFloat(ParameterSlot::lcrRight);
    lcr.sidesMute = loadBool(ParameterSlot::lcrSidesMute);
    lcr.leftMute = loadBool(ParameterSlot::lcrLeftMute);
    lcr.rightMute = loadBool(ParameterSlot::lcrRightMute);

    auto& mts = parameters.mts;
    mts.type = juce::roundToInt(loadFloat(ParameterSlot::mtsType));
    mts.active = active(Id::mts) && mts.type == 1;
    mts.mode = juce::roundToInt(loadFloat(ParameterSlot::mtsMode));
    mts.widthHz = loadFloat(ParameterSlot::mtsWidth);
    mts.amount = loadFloat(ParameterSlot::mtsAmount);
    mts.seed = juce::roundToInt(loadFloat(ParameterSlot::mtsSeed));
    mts.move = loadBool(ParameterSlot::mtsMove);
    mts.periodS = loadFloat(ParameterSlot::mtsPeriod);
    mts.window = juce::roundToInt(loadFloat(ParameterSlot::mtsWindow));
    mts.overlap = juce::roundToInt(loadFloat(ParameterSlot::mtsOverlap));
    mts.protectHz = loadFloat(ParameterSlot::mtsProtect);
    // MTS STATIC runs the comb with the same knobs as the former CMB module.
    mts.protectTopHz = loadFloat(ParameterSlot::mtsProtectTop);
    parameters.staticComb = parameters.comb;
    parameters.staticComb.active = active(Id::mts) && mts.type == 0 && mts.mode == 1;
    parameters.staticComb.protectHz = loadFloat(ParameterSlot::mtsProtect);
    parameters.staticComb.protectTopHz = loadFloat(ParameterSlot::mtsProtectTop);
    // STATIC + PHASE is Haas: the DELAY delays without their common knob.
    parameters.haas.active = active(Id::mts) && mts.type == 0 && mts.mode == 0;
    parameters.haas.leftDelayMs = loadBool(ParameterSlot::mtsHaasLeftBypass) ? 0.0f : loadFloat(ParameterSlot::mtsHaasLeft);
    parameters.haas.rightDelayMs = loadBool(ParameterSlot::mtsHaasRightBypass) ? 0.0f : loadFloat(ParameterSlot::mtsHaasRight);
    // SHIFT for Haas turns the right channel; 100 % of the comb period is 360 degrees.
    parameters.haasShift.active = parameters.haas.active && ! parameters.comb.combShiftBypass;
    parameters.haasShift.rightPhase = 3.6f * parameters.comb.combShift;

    auto& sat = parameters.sat;
    sat.active = active(Id::sat);
    // A bypassed setting plays at its neutral value; the stored one is kept.
    const auto bypassable = [&](ParameterSlot slot, ParameterSlot bypass, float neutral)
    {
        return loadBool(bypass) ? neutral : loadFloat(slot);
    };
    sat.inGainDb = bypassable(ParameterSlot::satInGain, ParameterSlot::satInGainBypass, 0.0f);
    sat.even = bypassable(ParameterSlot::satEven, ParameterSlot::satEvenBypass, 0.0f);
    sat.odd = bypassable(ParameterSlot::satOdd, ParameterSlot::satOddBypass, 0.0f);
    sat.evenSolo = loadBool(ParameterSlot::satEvenSolo);
    sat.oddSolo = loadBool(ParameterSlot::satOddSolo);
    sat.evenCurve = loadFloat(ParameterSlot::satEvenCurve);
    sat.oddCurve = loadFloat(ParameterSlot::satOddCurve);
    sat.harmonicSolo = { false, loadBool(ParameterSlot::satH2Solo), loadBool(ParameterSlot::satH3Solo), loadBool(ParameterSlot::satH4Solo), loadBool(ParameterSlot::satH5Solo), loadBool(ParameterSlot::satH6Solo), loadBool(ParameterSlot::satH7Solo), loadBool(ParameterSlot::satH8Solo) };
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
    sat.dynamics = bypassable(ParameterSlot::satDynamics, ParameterSlot::satDynamicsBypass, 0.0f);
    sat.dynamicsAttackMs = loadFloat(ParameterSlot::satDynamicsAttack);
    sat.dynamicsReleaseMs = loadFloat(ParameterSlot::satDynamicsRelease);
    sat.dynamicsSensitivityDb = loadFloat(ParameterSlot::satDynamicsSensitivity);
    sat.dynamicsKneeDb = loadFloat(ParameterSlot::satDynamicsKnee);
    sat.mix = bypassable(ParameterSlot::satMix, ParameterSlot::satMixBypass, 100.0f);
    sat.outputDb = bypassable(ParameterSlot::satOutput, ParameterSlot::satOutputBypass, 0.0f);
    sat.oversample = juce::roundToInt(bypassable(ParameterSlot::satOversample, ParameterSlot::satOversampleBypass, 0.0f));
    sat.delta = loadBool(ParameterSlot::satDelta);
    sat.dc = loadBool(ParameterSlot::satDc);
    sat.autoGain = loadBool(ParameterSlot::satAutoGain);

    // SIDE LR / SIDE MS live in MTS: a SAT engine with nothing else switched on.
    auto& side = parameters.mtsSide;
    side.sideDb = bypassable(ParameterSlot::mtsSide, ParameterSlot::mtsSideBypass, 0.0f);
    side.sideMid = loadFloat(ParameterSlot::mtsSideMid);
    side.asym = bypassable(ParameterSlot::mtsAsym, ParameterSlot::mtsAsymBypass, 0.0f);
    side.oddDb = bypassable(ParameterSlot::mtsOdd, ParameterSlot::mtsOddBypass, 0.0f);
    side.oddTurn = loadBool(ParameterSlot::mtsOddTurn);
    side.asymFloorDb = loadFloat(ParameterSlot::mtsAsymFloor);
    side.asymBalance = loadBool(ParameterSlot::mtsAsymBalance);
    side.sideBalance = loadBool(ParameterSlot::mtsSideBalance);
    side.oversample = juce::roundToInt(bypassable(ParameterSlot::mtsOversample, ParameterSlot::mtsOversampleBypass, 0.0f));
    side.active = active(Id::mts) && (side.sideDb > 0.0f || side.asym > 0.0f || side.oddDb > 0.0f);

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

void BlockChainProcessor::syncParameters(const ActiveBlocks& blocks)
{
    if (activeBlocks != blocks)
    {
        activeBlocks = blocks;
        markParametersDirty();
    }
    syncParameters();
}
