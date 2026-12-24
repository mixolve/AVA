#include "BlockDspCore.h"
#include <cmath>

namespace ava::modules::chain::dsp {
void DspCore::prepare(double sampleRate,int,int) {
    if(sampleRate<=0.)sampleRate=44100.;
    listen.prepare(sampleRate);gainStage.prepare(sampleRate);delay.prepare(sampleRate);
    phase.prepare(sampleRate);panorama.prepare(sampleRate);shear.prepare(sampleRate);
    msbal.prepare(sampleRate);ortho.prepare(sampleRate);rect.prepare(sampleRate);
    comb.prepare(sampleRate);staticComb.prepare(sampleRate);haas.prepare(sampleRate);haasShift.prepare(sampleRate);haasLows.prepare(sampleRate,haas.getMaximumLatencySamples()+PhaseProcessor::getMaximumLatencySamples());shift.prepare(sampleRate);varispeed.prepare(sampleRate);sibil.prepare(sampleRate);
    saturation.prepare(sampleRate);mtsSide.prepare(sampleRate);
    declick.prepare(sampleRate);
    centre.prepare(sampleRate);
    blur.prepare(sampleRate);
    std::size_t frames=1;
    while(frames<=std::size_t(getMaximumBlockLatencySamples(blocks::Id::mts,sampleRate)))frames*=2;
    mtsFrames.assign(frames,{});
    hasProcessedSamples=false;
    setParameters(parameters);
    reset();
}
void DspCore::reset() {
    listen.reset();gainStage.reset();delay.reset();phase.reset();panorama.reset();
    shear.reset();msbal.reset();ortho.reset();rect.reset();comb.reset();staticComb.reset();haas.reset();haasLows.reset();haasShift.reset();shift.reset();varispeed.reset();sibil.reset();
    saturation.reset();mtsSide.reset();
    declick.reset();
    centre.reset();
    blur.reset();
    std::fill(mtsFrames.begin(),mtsFrames.end(),MtsFrame{});mtsIndex=0;
    gainStage.setOrder(parameters.gainOrder);
    hasProcessedSamples=false;
}
void DspCore::setParameters(const Parameters& next) {
    parameters=next;
    if(!gain::valid(parameters.gainOrder))parameters.gainOrder=gain::defaultOrder;
    listen.setParameters(parameters.listen,hasProcessedSamples);
    gainStage.setParameters(parameters.gain,hasProcessedSamples);
    gainStage.setOrder(parameters.gainOrder);
    delay.setParameters(parameters.delay,hasProcessedSamples);
    phase.setParameters(parameters.phase,hasProcessedSamples);
    panorama.setParameters(parameters.panorama,hasProcessedSamples);
    shear.setParameters(parameters.shear,hasProcessedSamples);
    msbal.setParameters(parameters.msbal,hasProcessedSamples);
    ortho.setParameters(parameters.ortho,hasProcessedSamples);
    rect.setParameters(parameters.rect,hasProcessedSamples);
    comb.setParameters(parameters.comb,hasProcessedSamples);
    staticComb.setParameters(parameters.staticComb,hasProcessedSamples);
    haas.setParameters(parameters.haas,hasProcessedSamples);
    haasShift.setParameters(parameters.haasShift,hasProcessedSamples);
    haasLows.setFrequencies(parameters.mts.protectHz,parameters.mts.protectTopHz);
    shift.setParameters(parameters.shift,hasProcessedSamples);
    varispeed.setParameters(parameters.varispeed,hasProcessedSamples);
    sibil.setParameters(parameters.sibil,hasProcessedSamples);
    saturation.setParameters(parameters.sat);
    mtsSide.setParameters(parameters.mtsSide);
    declick.setParameters(parameters.declick);
    centre.setParameters(parameters.lcr);
    blur.setParameters(parameters.mts);
}
void DspCore::processStage(const blocks::Id id,double& left,double& right, bool stereo) noexcept {
    switch(id) {
    case blocks::Id::listen: listen.process(left,right);break;
    case blocks::Id::gain: gainStage.process(left,right);break;
    case blocks::Id::delay: delay.process(left,right);break;
    case blocks::Id::phase: phase.process(left,right);break;
    case blocks::Id::panorama: panorama.process(left,right);break;
    case blocks::Id::shear: shear.process(left,right);break;
    case blocks::Id::balance: msbal.process(left,right);break;
    case blocks::Id::ortho: ortho.process(left,right);break;
    case blocks::Id::rect: rect.process(left,right);break;
    case blocks::Id::comb: comb.process(left,right);break;
    case blocks::Id::shift: shift.process(left,right);break;
    case blocks::Id::varispeed: varispeed.process(left,right);break;
    case blocks::Id::nst: break;
    case blocks::Id::sat: saturation.process(left, right, stereo); break;
    case blocks::Id::declick: declick.process(left, right, stereo); break;
    case blocks::Id::sibil: sibil.process(left,right);break;
    case blocks::Id::lcr: centre.process(left,right);break;
    case blocks::Id::mts: processMts(left,right,stereo); break;
    }
}
int DspCore::getMtsRowLatency() const noexcept {
    return haas.getLatencySamples()+haasShift.getLatencySamples()+staticComb.getLatencySamples()+blur.getLatencySamples();
}
void DspCore::processMts(double& left,double& right,const bool stereo) noexcept {
    const auto mask=mtsFrames.size()-1;
    const auto rowLatency=getMtsRowLatency(),sideLatency=mtsSide.getLatencySamples();
    const auto latency=std::max(rowLatency,sideLatency);
    auto& frame=mtsFrames[mtsIndex&mask];
    frame.inputL=left;frame.inputR=right;frame.addedL=frame.addedR=0.;
    if(mtsSide.isActive()) {
        auto sideL=left,sideR=right;
        mtsSide.process(sideL,sideR,stereo);
        const auto& dry=mtsFrames[(mtsIndex-std::size_t(sideLatency))&mask];
        frame.addedL=sideL-dry.inputL;frame.addedR=sideR-dry.inputR;
    }
    haasLows.process(left,right,haas,haasShift);
    staticComb.process(left,right);
    if(blur.isActive())blur.process(left,right);
    frame.rowL=left;frame.rowR=right;
    // The quicker path waits for the slower one.
    const auto& row=mtsFrames[(mtsIndex-std::size_t(latency-rowLatency))&mask];
    const auto& side=mtsFrames[(mtsIndex-std::size_t(latency-sideLatency))&mask];
    left=row.rowL+side.addedL;right=row.rowR+side.addedR;
    ++mtsIndex;
}
bool DspCore::stageActive(const blocks::Id id) const noexcept {
    switch(id) {
    case blocks::Id::listen: return listen.isActive();
    case blocks::Id::gain: return gainStage.isActive();
    case blocks::Id::delay: return delay.isActive();
    case blocks::Id::phase: return phase.isActive();
    case blocks::Id::panorama: return panorama.isActive();
    case blocks::Id::shear: return shear.isActive();
    case blocks::Id::balance: return msbal.isActive();
    case blocks::Id::ortho: return ortho.isActive();
    case blocks::Id::rect: return rect.isActive();
    case blocks::Id::comb: return comb.isActive();
    case blocks::Id::shift: return shift.isActive();
    case blocks::Id::varispeed: return varispeed.isActive();
    case blocks::Id::sibil: return sibil.isActive();
    case blocks::Id::sat: return saturation.isActive();
    case blocks::Id::declick: return declick.isActive();
    case blocks::Id::lcr: return centre.isActive();
    case blocks::Id::mts: return haas.isActive() || haasShift.isActive() || staticComb.isActive() || blur.isActive() || mtsSide.isActive();
    case blocks::Id::nst: return false;
    }
    return false;
}
DspCore::StereoSample DspCore::processBlockSample(blocks::Id block,double left,double right, bool stereo) {
    hasProcessedSamples=true;
    if(stageActive(block))processStage(block,left,right,stereo);
    return {left,right};
}
int DspCore::getLatencySamples() const noexcept {
    return delay.getLatencySamples()+phase.getLatencySamples()+comb.getLatencySamples()
        +shift.getLatencySamples()+varispeed.getLatencySamples()+sibil.getLatencySamples()+saturation.getLatencySamples()+declick.getLatencySamples()+centre.getLatencySamples()+std::max(getMtsRowLatency(),mtsSide.getLatencySamples());
}
int DspCore::getMaximumBlockLatencySamples(const blocks::Id id, const double sampleRate) const noexcept
{
    switch (id)
    {
        case blocks::Id::delay: return delay.getMaximumLatencySamples();
        case blocks::Id::phase: return PhaseProcessor::getMaximumLatencySamples();
        case blocks::Id::comb: return comb.getMaximumLatencySamples();
        case blocks::Id::shift: return shift.getMaximumLatencySamples();
        case blocks::Id::varispeed: return varispeed.getMaximumLatencySamples();
        case blocks::Id::sibil:
            return int(std::ceil(sampleRate * ava::modules::sibil::maximumLookaheadMs / 1000.0));
        case blocks::Id::sat: return ava::modules::sat::latency.back();
        case blocks::Id::declick: return ava::modules::declick::Processor::latencySamples;
        case blocks::Id::lcr: return ava::modules::lcr::Processor::maxLatencySamples;
        case blocks::Id::mts: return std::max({ava::modules::mts::Processor::maxLatencySamples, staticComb.getMaximumLatencySamples(), haas.getMaximumLatencySamples()+PhaseProcessor::getMaximumLatencySamples(), ava::modules::sat::latency.back()+ava::modules::sat::Processor::getTurnSamples(sampleRate)});
        case blocks::Id::nst:
        case blocks::Id::listen:
        case blocks::Id::gain:
        case blocks::Id::panorama:
        case blocks::Id::shear:
        case blocks::Id::balance:
        case blocks::Id::ortho:
        case blocks::Id::rect: return 0;
    }
    return 0;
}
int DspCore::getBlockLatencySamples(const blocks::Id id) const noexcept {
    if(!stageActive(id))return 0;
    switch(id) {
    case blocks::Id::delay: return delay.getLatencySamples();
    case blocks::Id::phase: return phase.getLatencySamples();
    case blocks::Id::comb: return comb.getLatencySamples();
    case blocks::Id::shift: return shift.getLatencySamples();
    case blocks::Id::varispeed: return varispeed.getLatencySamples();
    case blocks::Id::sibil: return sibil.getLatencySamples();
    case blocks::Id::sat: return saturation.getLatencySamples();
    case blocks::Id::declick: return declick.getLatencySamples();
    case blocks::Id::lcr: return centre.getLatencySamples();
    case blocks::Id::mts: return std::max(getMtsRowLatency(),mtsSide.getLatencySamples());
    case blocks::Id::nst: return 0;
    case blocks::Id::listen:
    case blocks::Id::gain:
    case blocks::Id::panorama:
    case blocks::Id::shear:
    case blocks::Id::balance:
    case blocks::Id::ortho:
    case blocks::Id::rect: return 0;
    }
    return 0;
}
}
