#pragma once

#include <JuceHeader.h>
#include "ParameterLayout.h"
#include "DspUtilities.h"
#include <array>
#include <cstddef>

namespace ava::modules::chain::parameters
{
enum class ParameterType
{
    floating,
    boolean,
    choice,
};

enum class ParameterSlot : size_t
{
    gainMid,
    gainMidMute,
    gainSide,
    gainSideMute,
    gainL,
    gainLMute,
    gainR,
    gainRMute,
    gainLr,
    gainLrMute,
    halfPositive,
    halfNegative,
    fullPositive,
    fullNegative,
    left,
    right,
    law,
    impact,
    impactDirection,
    mid,
    side,
    degree,
    flipRight,
    listenLc,
    listenRc,
    listenMc,
    listenSc,
    listenLl,
    listenRr,
    listenMsPlus3,
    listenSs,
    stereoDelay,
    leftDelay,
    rightDelay,
    stereoPhase,
    leftPhase,
    rightPhase,
    combCount,
    combShift,
    combShiftBypass,
    combCountBypass,
    gainStereoBypass,
    gainLeftBypass,
    gainRightBypass,
    gainMidBypass,
    gainSideBypass,
    combMix,
    shiftPitch,
    shiftFrequency,
    shiftWindow,
    shiftPitchMode,
    shiftDetector,
    shiftTransients,
    shiftIndependentPhase,
    shiftOrder,
    shiftQ,
    shiftGainOrig,
    shiftGainPitched,
    varispeedRate,
    varispeedThreshold, varispeedRetrigger, varispeedCrossfade, varispeedPreserve, varispeedUnits, varispeedQuality,
    shiftSoloOrig,
    shiftSoloPitched,
    shiftGainOrigBypass,
    shiftGainPitchedBypass,
    sibilDetectorLevel, sibilSensitivity, sibilNoise, sibilFade, sibilGainS, sibilGainTonal,
    sibilSoloS, sibilSoloTonal, sibilLookahead, sibilHold,
    satInGain,
    satEven,
    satOdd,
    satH2,
    satH3,
    satH4,
    satH5,
    satDynamics,
    satMix,
    satOutput,
    satOversample,
    satDelta,
    satDc,
    satAutoGain,
    mtsSide,
    satH2Phase,
    satH3Phase,
    satH4Phase,
    satH5Phase,
    satDynamicsAttack,
    satDynamicsRelease,
    satDynamicsSensitivity,
    satDynamicsKnee,
    satH1, satH6, satH7, satH8,
    satH1Phase, satH6Phase, satH7Phase, satH8Phase,
    nstStrength,
    nstSteps,
    nstMode,
    nstCfg,
    nstApg,
    nstSeedLeft,
    nstSeedRight,
    nstChunks,
    dclSensitivity, dclMaxWidth,
    dclDelta,
    nstSourceGain,
    satEvenBypass, satOddBypass, mtsSideBypass, satDynamicsBypass, satOversampleBypass,
    satH1Bypass, satH2Bypass, satH3Bypass, satH4Bypass, satH5Bypass, satH6Bypass, satH7Bypass, satH8Bypass,
    mtsSideBalance, mtsSideMid, mtsAsym, mtsAsymBypass, mtsAsymBalance, mtsAsymFloor, mtsOdd, mtsOddBypass, mtsOddTurn, satEvenSolo, satOddSolo,
    satH2Solo, satH3Solo, satH4Solo, satH5Solo, satH6Solo, satH7Solo, satH8Solo, satEvenCurve, satOddCurve,
    lcrMethod, lcrWindow, lcrOverlap, lcrSmooth, lcrMaskSmooth,
    lcrCenter, lcrCenterMute, lcrSides, lcrSidesMute, lcrLeft, lcrRight,
    mtsAmount, mtsSeed, mtsWindow, mtsOverlap, mtsProtect, mtsPeriod, mtsMove, mtsMode, mtsWidth, mtsType, mtsHaasLeft, mtsHaasRight, mtsProtectTop, mtsOversample,
    mtsHaasLeftBypass, mtsHaasRightBypass, mtsOversampleBypass,
    stereoDelayBypass, leftDelayBypass, rightDelayBypass, stereoPhaseBypass, leftPhaseBypass, rightPhaseBypass,
    lcrCenterBypass, lcrSidesBypass, lcrLeftBypass, lcrRightBypass, lcrLeftMute, lcrRightMute, shiftPitchBypass, shiftQBypass, varispeedRateBypass, midBypass, sideBypass, degreeBypass, impactBypass, satInGainBypass, satMixBypass, satOutputBypass,
    count
};

inline constexpr size_t numParameterSlots = static_cast<size_t>(ParameterSlot::count);

using ava::modules::parameters::ControlMetadata;
using ava::modules::parameters::ControlPolicy;

struct ParameterSpec
{
    const char* suffix = "";
    ParameterType type = ParameterType::floating;
    float min = 0.0f;
    float max = 1.0f;
    float step = 0.01f;
    float defaultValue = 0.0f;
    const char* label = "";
    int displayDecimals = 2;
    const char* bypassSuffix = "";
    ControlMetadata control {};
};

struct HostLabel
{
    const char* block;
    const char* label;
};

struct SlotDefinition
{
    ParameterSlot slot;
    ParameterSpec spec;
    HostLabel hostLabel;
};

constexpr size_t toIndex(const ParameterSlot slot) noexcept
{
    return static_cast<size_t>(slot);
}
}
