#pragma once

#include "BlockDspParameters.h"
#include "SampleRangeBank.h"
#include "../listen/Processor.h"
#include "../gains/Processor.h"
#include "../delay/Processor.h"
#include "../phase/Processor.h"
#include "../pan/Processor.h"
#include "../shear/Processor.h"
#include "../msbal/Processor.h"
#include "../ort/Processor.h"
#include "../rect/Processor.h"
#include "../cmb/Processor.h"
#include "../fshift/Processor.h"
#include "../vspeed/Processor.h"
#include "../sibil/Processor.h"
#include "../sat/Processor.h"
#include "../declick/Processor.h"
#include "../lcr/Processor.h"
#include "../mts/Processor.h"
#include "../mts/LowKeeper.h"

#include <array>
#include <optional>
#include <vector>
#include <cstdint>

namespace ava::modules::chain::dsp {
// Dispatches independently ordered blocks. Each block owns its configuration,
// smoothing and delay/phase/engine state; the render graph owns stack transitions.
class DspCore final {
public:
    using Parameters=BlockParameters;
    struct StereoSample { double left=0.,right=0.; };
    void prepare(double sampleRate,int maxBlockSize,int numChannels);
    void reset();
    void setParameters(const Parameters& next);
    StereoSample processBlockSample(blocks::Id block,double left,double right, bool stereo);
    int getLatencySamples() const noexcept;
    std::uint64_t getDclRepairedClickCount() const noexcept { return declick.getRepairedClickCount(); }
    void clearDclRepairedClickCount() noexcept { declick.clearRepairedClickCount(); }
    int getBlockLatencySamples(blocks::Id id) const noexcept;
    int getMaximumBlockLatencySamples(blocks::Id id, double sampleRate) const noexcept;
    void beginSibilBlock(std::optional<int64_t> sample,std::optional<bool> playing,int length) noexcept {
        sibil.beginBlock(sample,playing,length);
    }
    void beginVarispeedBlock(std::optional<int64_t> sample,std::optional<bool> playing=std::nullopt,bool offline=false) noexcept {
        varispeed.beginBlock(sample,playing,offline);
    }
private:
    void processStage(blocks::Id id,double& left,double& right, bool stereo) noexcept;
    // MTS: the comb and the Side path (BIAS, ASYM, ODD) both hear the module
    // input, and what the Side path changes is added to what the comb made.
    void processMts(double& left,double& right,bool stereo) noexcept;
    int getMtsRowLatency() const noexcept;
    struct MtsFrame { double inputL=0.,inputR=0.,rowL=0.,rowR=0.,addedL=0.,addedR=0.; };
    std::vector<MtsFrame> mtsFrames;
    std::size_t mtsIndex=0;
    bool stageActive(blocks::Id id) const noexcept;
    ListenProcessor listen;
    GainProcessor gainStage;
    DelayProcessor delay;
    PhaseProcessor phase;
    PanoramaProcessor panorama;
    ShearProcessor shear;
    MsbalProcessor msbal;
    OrthoProcessor ortho;
    RectProcessor rect;
    CombProcessor comb, staticComb;
    DelayProcessor haas;
    mts::LowKeeper haasLows;
    PhaseProcessor haasShift;
    ShiftProcessor shift;
    VarispeedProcessor varispeed;
    SibilProcessor sibil;
    sat::Processor saturation, mtsSide;
    declick::Processor declick;
    lcr::Processor centre;
    mts::Processor blur;
    Parameters parameters;
    bool hasProcessedSamples=false;
};
using ProcessorBank=ava::modules::SampleRangeBank<DspCore>;
}
