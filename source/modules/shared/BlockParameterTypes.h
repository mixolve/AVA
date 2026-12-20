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
    listenBypass,
    gainBypass,
    delayBypass,
    phaseBypass,
    panoramaBypass,
    shearBypass,
    balanceBypass,
    orthoBypass,
    rectBypass,
    gainStereoBypass,
    gainLeftBypass,
    gainRightBypass,
    gainMidBypass,
    gainSideBypass,
    listenHidden,
    gainHidden,
    delayHidden,
    phaseHidden,
    panoramaHidden,
    shearHidden,
    balanceHidden,
    orthoHidden,
    rectHidden,
    combHidden,
    delayLinkOpp,
    combMix,
    shiftPitch,
    shiftFrequency,
    shiftBypass,
    shiftHidden,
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
    varispeedThreshold, varispeedRetrigger, varispeedCrossfade, varispeedPreserve, varispeedBypass, varispeedHidden, varispeedUnits, varispeedQuality,
    shiftSoloOrig,
    shiftSoloPitched,
    shiftGainOrigBypass,
    shiftGainPitchedBypass,
    sibilDetectorLevel, sibilSensitivity, sibilNoise, sibilFade, sibilGainS, sibilGainTonal, sibilSoloS, sibilSoloTonal, sibilBypass, sibilHidden,
    sibilLookahead,
    sibilHold,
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
    satBypass,
    satHidden,
    satMakeSideMs,
    satMakeSideLr,
    nstBypass,
    nstHidden,
    // Append to preserve the order of existing parameter slot indices.
    satH2Phase,
    satH3Phase,
    satH4Phase,
    satH5Phase,
    // Append: do not shift established host parameter slot indices.
    satDynamicsAttack,
    satDynamicsRelease,
    satDynamicsSensitivity,
    // Append new parameters to preserve host slot numbering.
    satDynamicsKnee,
    // New harmonics append after all established host slots.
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
    // DCL slots are appended: all pre-existing host parameter IDs stay stable.
    dclSensitivity, dclMaxWidth,
    dclDelta, dclBypass, dclHidden,
    nstSourceGain,
    // SAT per-setting bypasses, appended to keep host slot numbering.
    satEvenBypass, satOddBypass, satMakeSideLrBypass, satMakeSideMsBypass, satDynamicsBypass, satOversampleBypass,
    satH1Bypass, satH2Bypass, satH3Bypass, satH4Bypass, satH5Bypass, satH6Bypass, satH7Bypass, satH8Bypass,
    satSideLrBias,
    satSideMsDrive,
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
