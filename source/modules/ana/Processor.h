#pragma once
#include <JuceHeader.h>
#include "../shared/ParameterHost.h"
#include "AnalyzerPage.h"
#include "OfflineAnalysisResult.h"
#include "ScopSettings.h"
#include "SpecProcessor.h"
#include "CorrProcessor.h"
#include "LvlsProcessor.h"
#include "ScopRealtimeProcessor.h"
#include <memory>

namespace ava::modules::ana_module {
class ReaperSourceProvider;
const char* resolveParameterId(const juce::AudioProcessorValueTreeState&, const char*) noexcept;
class Processor final : private juce::AudioProcessorValueTreeState::Listener, private juce::AsyncUpdater {
public:
    static constexpr const char* scopEqualHeightParameterId="scop/equal-height";
    static constexpr const char* scopOverallFullParameterId="scop/overall-full";
    static constexpr const char* scopClearParameterId="scop/clear";
    static constexpr const char* dockSizeParameterId="unit/main/dock-count";
    static constexpr const char* analysisModeParameterId = "mode";
    static constexpr const char* offlineMonitorParameterId = "unit/main/monitor";
    static constexpr const char* offlineKeepSecondTakeParameterId = "unit/main/kst";
    static constexpr const char* offlineRefreshParameterId = "unit/main/refr";
    static constexpr const char* compensationParameterId = "unit/compensation";
    static constexpr const char* scopLeftToRightParameterId = "scop/left-to-right";
    static constexpr const char* specResetClickParameterId = "spec/freq/reset-click";
    static constexpr const char* specSplitViewParameterId = "spec/freq/split-view";
    static constexpr const char* corrResetClickParameterId = "corr/phase/reset-click";
    static constexpr const char* lvlsResetClickParameterId = "lvls/reset-click";
    static constexpr const char* moduleParameterId = "module";
    // Five display choices share the selected analyzer and SPEC view.
    static constexpr const char* displayChoiceParameterId = "unit/display";
    static constexpr const char* screensaverParameterId = "screensaver";
    static constexpr const char* specViewParameterId = "spec/view";
    static constexpr const char* scopTimeParameterId = "scop/time";
    static constexpr const char* scopTimeBaseParameterId = "scop/time-base";
    static constexpr const char* scopNoteLengthParameterId = "scop/note-length";
    static constexpr const char* scopStyleParameterId = "scop/style";
    static constexpr const char* scopOpacityParameterId = "scop/opacity";
    static constexpr const char* scopSlopeParameterId = "scop/slope";
    static constexpr const char* scopHorizontalZoomControlsParameterId = "scop/zoom-horiz";
    static constexpr const char* scopVerticalZoomControlsParameterId = "scop/zoom-vert";
    static constexpr const char* scopVerticalReadoutsParameterId = "scop/ro-vert";
    static constexpr const char* scopHorizontalReadoutsParameterId = "scop/ro-horiz";
    static constexpr const char* scopMonitorControlsParameterId = "scop/monitor";
    static constexpr const char* scopOverallMonitorParameterId = "scop/overall-monitor";
    static constexpr const char* scopToolsParameterId = "scop/tools";
    static constexpr const char* scopLinkedNormalizeParameterId = "scop/normalize-all";
    static constexpr const char* specFftSizeParameterId = "spec/freq/fft-size";
    static constexpr const char* specFftOverlapParameterId = "spec/freq/fft-overlap";
    static constexpr const char* specMapTimeOverlapParameterId = "spec/map/time-overlap";
    static constexpr const char* specMapTimeParameterId = "spec/map/time";
    static constexpr const char* specMapTimeBaseParameterId = "spec/map/time-base";
    static constexpr const char* specMapNoteLengthParameterId = "spec/map/note-length";
    static constexpr const char* specMapColourMapParameterId = "spec/map/palette";
    static constexpr const char* specMapTimeRangeStartParameterId = "spec/map/time-range-start";
    static constexpr const char* specMapTimeRangeEndParameterId = "spec/map/time-range-end";
    static constexpr const char* specAverageTimeParameterId = "spec/freq/avg-time";
    static constexpr const char* specSmoothingParameterId = "spec/freq/smoothing";
    static constexpr const char* specFrequencyScaleParameterId = "spec/freq/freq-scale";
    static constexpr const char* specFilledDisplayParameterId = "spec/freq/filled";
    static constexpr const char* specSecondGraphParameterId = "spec/freq/graph-2";
    static constexpr const char* specFirstGraphTypeParameterId = "spec/freq/graph-1-type";
    static constexpr const char* specFirstGraphAofParameterId = "spec/freq/graph-1-aof";
    static constexpr const char* specSecondGraphTypeParameterId = "spec/freq/graph-2-type";
    static constexpr const char* specFirstGraphColourParameterId = "spec/freq/graph-1-color";
    static constexpr const char* specSecondGraphColourParameterId = "spec/freq/graph-2-color";
    static constexpr const char* specGraphOpacityParameterId = "spec/freq/graph-opacity";
    static constexpr const char* specAntiAliasParameterId = "spec/freq/anti-alias";
    static constexpr const char* specMapHighQualityRenderingParameterId = "spec/map/hi-quality";
    static constexpr const char* specMapLeftToRightParameterId = "spec/map/left-to-right";
    static constexpr const char* specSlopeParameterId = "spec/freq/slope";
    static constexpr const char* specLowParameterId = "spec/freq/low";
    static constexpr const char* specHighParameterId = "spec/freq/high";
    static constexpr const char* specRangeLowParameterId = "spec/freq/range-low";
    static constexpr const char* specRangeHighParameterId = "spec/freq/range-high";
    static constexpr const char* specHorizontalReadoutsParameterId = "spec/freq/ro-horiz";
    static constexpr const char* specVerticalReadoutsParameterId = "spec/freq/ro-vert";
    static constexpr const char* specClearOnPlayParameterId = "spec/freq/clear-on-play";
    static constexpr const char* specCursorReadoutParameterId = "spec/freq/cur-hzr";
    static constexpr const char* specCursorVerticalReadoutParameterId = "spec/freq/cur-vert";
    static constexpr const char* specCursorNotesParameterId = "spec/freq/cur-note";
    static constexpr const char* specHorizontalZoomParameterId = "spec/freq/zoom-horiz";
    static constexpr const char* specVerticalZoomParameterId = "spec/freq/zoom-vert";
    static constexpr const char* specMonitorModeParameterId = "spec/freq/monitor-mode";
    static constexpr const char* corrFftSizeParameterId = "corr/phase/fft-size";
    static constexpr const char* corrFftOverlapParameterId = "corr/phase/fft-overlap";
    static constexpr const char* corrAverageTimeParameterId = "corr/phase/avg-time";
    static constexpr const char* corrSmoothingParameterId = "corr/phase/smoothing";
    static constexpr const char* corrFrequencyScaleParameterId = "corr/phase/freq-scale";
    static constexpr const char* corrAntiAliasParameterId = "corr/phase/anti-alias";
    static constexpr const char* corrFilledDisplayParameterId = "corr/phase/filled";
    static constexpr const char* corrSecondGraphParameterId = "corr/phase/graph-2";
    static constexpr const char* corrFirstGraphTypeParameterId = "corr/phase/graph-1-type";
    static constexpr const char* corrSecondGraphTypeParameterId = "corr/phase/graph-2-type";
    static constexpr const char* corrFirstGraphColourParameterId = "corr/phase/graph-1-color";
    static constexpr const char* corrSecondGraphColourParameterId = "corr/phase/graph-2-color";
    static constexpr const char* corrGraphOpacityParameterId = "corr/phase/graph-opacity";
    static constexpr const char* corrClearOnPlayParameterId = "corr/phase/clear-on-play";
    static constexpr const char* corrHorizontalReadoutsParameterId = "corr/phase/ro-horiz";
    static constexpr const char* corrVerticalReadoutsParameterId = "corr/phase/ro-vert";
    static constexpr const char* corrCursorNotesParameterId = "corr/phase/cur-note";
    static constexpr const char* corrCursorReadoutParameterId = "corr/phase/cur-hzr";
    static constexpr const char* corrCursorVerticalReadoutParameterId = "corr/phase/cur-vert";
    static constexpr const char* corrHorizontalZoomParameterId = "corr/phase/zoom-horiz";
    static constexpr const char* corrVerticalZoomParameterId = "corr/phase/zoom-vert";
    static constexpr const char* corrModeParameterId = "corr/mode";
    static constexpr const char* corrLowParameterId = "corr/phase/low";
    static constexpr const char* corrHighParameterId = "corr/phase/high";
    static constexpr const char* corrRangeLowParameterId = "corr/phase/range-low";
    static constexpr const char* corrRangeHighParameterId = "corr/phase/range-high";
    static constexpr const char* lvlsPeakRangeHighParameterId = "lvls/peak-rms/range-high";
    static constexpr const char* lvlsPeakRangeLowParameterId = "lvls/peak-rms/range-low";
    static constexpr const char* lvlsRmsWindowMsParameterId = "lvls/peak-rms/rms-window";
    static constexpr const char* lvlsReadoutIntervalMsParameterId = "lvls/readout-interval";
    static constexpr const char* lvlsPeakHoldMsParameterId = "lvls/peak-rms/peak-hold";
    static constexpr const char* lvlsLoudnessRangeHighParameterId = "lvls/loudness/range-high";
    static constexpr const char* lvlsLoudnessRangeLowParameterId = "lvls/loudness/range-low";
    static constexpr const char* lvlsClearOnPlayParameterId = "lvls/clear-on-play";
    static constexpr const char* lvlsPeakRmsVisibleParameterId = "lvls/peak-rms/visible";
    static constexpr const char* lvlsLoudnessVisibleParameterId = "lvls/loudness/visible";
    static constexpr const char* lvlsMetricsVisibleParameterId = "lvls/metrics/visible";
    static constexpr const char* lvlsPeakModeParameterId = "lvls/peak-rms/mode";
    static constexpr const char* lvlsStereoInputParameterId = "lvls/loudness/stereo-input";
    static constexpr const char* lvlsLoudnessChannelParameterId = "lvls/loudness/channel";
    static constexpr const char* lvlsMidSideModeParameterId = "lvls/peak-rms/ms-mode";
    static constexpr const char* crossoverCountParameterId = "scop/cross-count";
    static constexpr const char* editorWindowOpenStateKey = "ana.editor.open";
    static constexpr const char* editorWidthStateKey = "ana.editor.width";
    static constexpr const char* editorHeightStateKey = "ana.editor.height";
    // One atomic property for the native window position. The X/Y keys are
    // read for compatibility with V3 project chunks.
    static constexpr const char* editorPositionStateKey = "ana.editor.position";
    // Canonical project geometry (native logical X/Y, component width/height).
    static constexpr const char* editorBoundsStateKey = "ana.editor.bounds";
    static constexpr const char* editorXStateKey = "ana.editor.x";
    static constexpr const char* editorYStateKey = "ana.editor.y";
    static constexpr const char* scopSingleViewStateKey = "ana.scop.singleView";
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numBands> scopBandHeightStateKeys {
        "ana.scop.height1", "ana.scop.height2", "ana.scop.height3",
        "ana.scop.height4", "ana.scop.height5", "ana.scop.height6"
    };
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numCrossovers> crossoverParameterIds {
        "scop/cross-1", "scop/cross-2", "scop/cross-3", "scop/cross-4", "scop/cross-5"
    };
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numBands> scopChannelModeParameterIds {
        "scop/band-1/mode", "scop/band-2/mode", "scop/band-3/mode",
        "scop/band-4/mode", "scop/band-5/mode", "scop/band-6/mode"
    };
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numBands> scopVerticalZoomParameterIds {
        "scop/band-1/zoom", "scop/band-2/zoom", "scop/band-3/zoom",
        "scop/band-4/zoom", "scop/band-5/zoom", "scop/band-6/zoom"
    };
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numBands> scopNormalizeParameterIds {
        "scop/band-1/normalize", "scop/band-2/normalize", "scop/band-3/normalize",
        "scop/band-4/normalize", "scop/band-5/normalize", "scop/band-6/normalize"
    };
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numBands> scopRangeStartParameterIds {
        "scop/band-1/range-start", "scop/band-2/range-start", "scop/band-3/range-start",
        "scop/band-4/range-start", "scop/band-5/range-start", "scop/band-6/range-start"
    };
    inline static constexpr std::array<const char*, ana::dsp::LinkwitzRileyCrossover::numBands> scopRangeEndParameterIds {
        "scop/band-1/range-end", "scop/band-2/range-end", "scop/band-3/range-end",
        "scop/band-4/range-end", "scop/band-5/range-end", "scop/band-6/range-end"
    };



    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }
    const juce::AudioProcessorValueTreeState& getParameters() const noexcept { return parameters; }
    juce::RangedAudioParameter* getActiveParameter(const char*) const noexcept;
    const char* resolveParameterId(const char*) const noexcept;
    void clearSpecProcessor() noexcept { specProcessor.requestClear(); }
    void clearCorrProcessor() noexcept { corrProcessor.requestClear(); }
    void clearLvlsProcessor() noexcept { lvlsProcessor.requestClear(); }
    uint64_t getScopClearRevision() const noexcept { return scopClearRevision.load(); }
    void requestScopClear() { if (!isOfflineMode()) scopClearRevision.fetch_add(1); }
    void setOfflineProvider(ReaperSourceProvider* provider) noexcept { offlineProvider = provider; }
    void requestOfflineAnalysis(size_t columns, bool force = false, bool map = false, size_t rows = 2);
    std::shared_ptr<const ana::offline::AnalysisResult> getAnalysisResult() const;
    juce::Image getCachedOfflineSpectrogramImage() const { return cachedMap; }
    void setCachedOfflineSpectrogramImage(const juce::Image& image) { cachedMap = image; }
    bool isOfflineAvailable() const noexcept;
    int getOfflineTrackNumber() const { return 0; }
    juce::String getOfflineTrackName() const { return "ANA"; }
    int getSelectedOfflineTakeNumber() const noexcept;
    void setSelectedOfflineTakeNumber(int);
    void forceOfflineRefresh();
    void cancelOfflineAnalysis();
    bool isControlParameterInteractionEnabled(const juce::String& id) const;
    void setPlainParameter(const char*, float);
    void setDisplayChoice(int);
    int getDisplayChoiceIndex() const noexcept;
    double getScopTimeMilliseconds() const noexcept;
    bool isScopTimeNoteBased() const noexcept;
    double getSpecMapTimeMilliseconds() const noexcept;
    bool isSpecMapTimeNoteBased() const noexcept;
    bool isScopFilledStyle() const noexcept;
    float getScopOpacity() const noexcept;
    bool areScopHorizontalZoomControlsVisible() const noexcept;
    bool areScopVerticalZoomControlsVisible() const noexcept;
    bool areScopHorizontalReadoutsVisible() const noexcept;
    bool areScopVerticalReadoutsVisible() const noexcept;
    bool areScopMonitorControlsVisible() const noexcept;
    bool areScopToolsVisible() const noexcept;
    ana::ScopChannelMode getScopChannelMode(size_t) const noexcept;
    ana::ScopChannelMode getScopOverallMonitorMode() const noexcept;
    float getScopVerticalZoomDecibels(size_t) const noexcept;
    bool isScopBandNormalized(size_t) const noexcept;
    bool isScopLinkedNormalized() const noexcept;
    bool areScopBandsEqualHeight() const noexcept;
    void setScopBandsEqualHeight(bool);
    std::array<float, ana::dsp::LinkwitzRileyCrossover::numBands> getScopBandHeightWeights() const noexcept;
    int getScopSingleViewBand() const noexcept;
    bool isScopFullSourceView() const noexcept;
    void setCorrMode(int);
    void constrainCorrRangeForMode(int);
    void setScopBandHeightWeights(const std::array<float, ana::dsp::LinkwitzRileyCrossover::numBands>&);
    void setAnalyzerPageState(ana::AnalyzerPage);
    void setSpecMapView(bool);
    void setScopSingleViewBand(int);
    void setScopFullSourceView(bool);
    void setScopChannelMode(size_t, ana::ScopChannelMode);
    void setScopVerticalZoomDecibels(size_t, float);
    void setScopBandNormalized(size_t, bool);
    void setScopLinkedNormalized(bool);
    void setHostTempo(double bpm) noexcept { if (bpm > 0.0) hostTempoBpm.store(bpm, std::memory_order_relaxed); }
    Processor();
    ~Processor() override;
    void prepareToPlay(double, int);
    void releaseResources();
    void resetRealtimeAnalysis();
    void analyse(const juce::AudioBuffer<float>&, int transportState);
    int getHostTransportState() const noexcept { return hostTransport.load(std::memory_order_relaxed); }
    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return parameters; }
    const juce::AudioProcessorValueTreeState& getValueTreeState() const noexcept { return parameters; }
    std::atomic<float>* getRawParameterValue(const char*) const noexcept;
    bool isParameterEnabled(const char*) const noexcept;
    ana::AnalyzerPage getAnalyzerPageState() const noexcept;
    bool isSpecMapView() const noexcept;
    bool isOfflineMode() const noexcept;
    int getCorrModeIndex() const noexcept;
    size_t getCrossoverCount() const noexcept;
    ana::dsp::LinkwitzRileyCrossover::CrossoverFrequencies getCrossoverFrequencies() const noexcept;
    void getStateInformation(juce::MemoryBlock&) const;
    bool setStateInformation(const void*, int);
    ana::spec::SpecProcessor& getSpecProcessor() noexcept { return specProcessor; }
    ana::corr::CorrProcessor& getCorrProcessor() noexcept { return corrProcessor; }
    ana::lvls::LvlsProcessor& getLvlsProcessor() noexcept { return lvlsProcessor; }
    ana::MultibandScop& getMultibandScop() noexcept { return multibandScop; }
private:
    // These controls have model-side consequences in addition to the APVTS
    // value itself. A fixed bitset lets automation defer UI/REAPER work without
    // allocating a queue or executing it inside a parameter callback.
    inline static constexpr std::array<const char*, 16> semanticParameters {
        displayChoiceParameterId, analysisModeParameterId, offlineMonitorParameterId,
        offlineKeepSecondTakeParameterId, corrModeParameterId, scopOverallFullParameterId,
        scopEqualHeightParameterId, lvlsPeakRmsVisibleParameterId, lvlsLoudnessVisibleParameterId,
        lvlsMetricsVisibleParameterId, crossoverCountParameterId,
        crossoverParameterIds[0], crossoverParameterIds[1], crossoverParameterIds[2],
        crossoverParameterIds[3], crossoverParameterIds[4]
    };
    void parameterChanged(const juce::String&, float) override;
    void handleAsyncUpdate() override;
    void applyControlParameterChange(const juce::String& id);
    std::atomic<unsigned> pendingSemanticParameters {0};
    std::atomic<bool> restoringParameters {false};
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    ava::ModuleParameterHost parameterHost;
    juce::AudioProcessorValueTreeState parameters;
    juce::AudioBuffer<float> analysisScratch;
    ana::MultibandScop multibandScop;
    ana::spec::SpecProcessor specProcessor;
    ana::corr::CorrProcessor corrProcessor;
    ana::lvls::LvlsProcessor lvlsProcessor;
    ReaperSourceProvider* offlineProvider = nullptr; // message-thread only; detached before provider destruction
    juce::Image cachedMap;
    std::atomic<uint64_t> scopClearRevision { 0 };
    std::atomic<double> hostTempoBpm { 120.0 };
    std::atomic<int> hostTransport { -1 };
    bool applyingControlParameterChange = false; // message thread only
    bool hostWasPlaying = false;
    bool processingOffline = false;
};
}

using AnaModuleProcessor = ava::modules::ana_module::Processor;
