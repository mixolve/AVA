#include "Processor.h"
#include "../shared/DspUtilities.h"
#include <cmath>
#include <algorithm>
namespace ava::modules::chain::dsp {
void CombProcessor::prepare(double rate) {
    sampleRate=rate>0?rate:44100.;
    engine.prepare(sampleRate);
    split.prepare({sampleRate,512u,2u});topSplit.prepare({sampleRate,512u,2u});
    for(auto& channel:dryBuffer)channel.assign(size_t(engine.getLatencySamples()),0.);
    resetComb();smoothedMix=targetMix;ramp=0;
}
void CombProcessor::reset() {resetComb();smoothedMix=targetMix;ramp=0;}
void CombProcessor::resetComb() noexcept {
    engine.reset();
    split.reset();topSplit.reset();
    for(auto& channel:dryBuffer)std::fill(channel.begin(),channel.end(),0.);
    position=0;
}
void CombProcessor::setParameters(const ava::modules::comb::Parameters& p,bool processed) {
    const auto wasEnabled=enabled;
    enabled=p.combCount>0&&!p.combCountBypass&&p.active;
    const auto wanted=double(juce::jmax(0.f,p.protectHz));
    if(wanted>0.) {
        if(!(protectHz>0.))split.reset();
        split.setCutoffFrequency(std::min(wanted,.45*sampleRate));
    }
    protectHz=wanted;
    const auto wantedTop=double(p.protectTopHz);
    if(wantedTop<20000.) {
        if(!(topHz<20000.))topSplit.reset();
        topSplit.setCutoffFrequency(std::min(wantedTop,.45*sampleRate));
    }
    topHz=wantedTop;
    targetMix=double(juce::jlimit(0.f,100.f,p.combMix))*.01;
    if(enabled)engine.setComb(float(juce::jlimit(2,100,p.combCount)));
    engine.setShift(p.combShiftBypass?0.f:juce::jlimit(-50.f,50.f,p.combShift));
    if(!processed) {smoothedMix=targetMix;ramp=0;}
    else ramp=juce::jmax(1,int(sampleRate*.005));
    if(wasEnabled!=enabled)resetComb();
}
void CombProcessor::process(double& left,double& right) noexcept {
    if(ramp>0) {smoothedMix+=(targetMix-smoothedMix)/ramp;--ramp;}
    if(!enabled||dryBuffer[0].empty()||dryBuffer[1].empty())return;
    const auto dryLeft=dryBuffer[0][position],dryRight=dryBuffer[1][position];
    dryBuffer[0][position]=left;dryBuffer[1][position]=right;
    if(++position==dryBuffer[0].size())position=0;
    const auto output=engine.process(float(.5*(left+right)));
    auto wetLeft=double(output[0]),wetRight=double(output[1]);
    if(protectHz>0.) {
        // The difference loses its lows. The sum gets the same phase turn, so
        // the comb above the frequency stays as it was and mono stays flat.
        double midLow=0.,midHigh=0.,sideLow=0.,sideHigh=0.;
        split.processSample(0,.5*(wetLeft+wetRight),midLow,midHigh);
        split.processSample(1,.5*(wetLeft-wetRight),sideLow,sideHigh);
        const auto mid=midLow+midHigh,side=sideHigh;
        wetLeft=mid+side;wetRight=mid-side;
    }
    if(topHz<20000.) {
        double midLow=0.,midHigh=0.,sideLow=0.,sideHigh=0.;
        topSplit.processSample(0,.5*(wetLeft+wetRight),midLow,midHigh);
        topSplit.processSample(1,.5*(wetLeft-wetRight),sideLow,sideHigh);
        const auto mid=midLow+midHigh,side=sideLow;
        wetLeft=mid+side;wetRight=mid-side;
    }
    left=dryLeft*(1.-smoothedMix)+wetLeft*smoothedMix;
    right=dryRight*(1.-smoothedMix)+wetRight*smoothedMix;
}
}
