#pragma once
#include "ScopRealtimeView.h"
#include "ScopOfflineView.h"
#include "Processor.h"
class AnaScopView final : public juce::Component
{
public:
    explicit AnaScopView(AnaModuleProcessor& owner) : processor(owner), realtime(owner), offline(owner)
    {
        addChildComponent(realtime); addChildComponent(offline);
        refreshMode();
    }
    void syncFullSourceView()
    {
        const bool full = processor.isScopFullSourceView();
        if (processor.isOfflineMode()) offline.setFullSourceView(full);
        else realtime.setFullSourceView(full);
    }
    void refreshMode()
    {
        syncFullSourceView();
        realtime.setVisible(!processor.isOfflineMode());
        offline.setVisible(processor.isOfflineMode());
        resized();
    }
    void resized() override { realtime.setBounds(getLocalBounds()); offline.setBounds(getLocalBounds()); }
    void setFrozen(bool value) { realtime.setFrozen(value); }
    bool isFrozen() const noexcept { return realtime.isFrozen(); }
    void refreshWaveform() { if (processor.isOfflineMode()) offline.refreshWaveform(); }
    void refreshBandLayout() { realtime.refreshBandLayout(); offline.refreshBandLayout(); }
    void setLinkedNormalization(bool enabled)
    {
        if (processor.isOfflineMode()) offline.setLinkedNormalization(enabled);
        else realtime.setLinkedNormalization(enabled);
    }
    void refreshDisplaySettings() { if (processor.isOfflineMode()) offline.refreshDisplaySettings(); else realtime.refreshDisplaySettings(); }
private:
    AnaModuleProcessor& processor;
    AnaRealtimeScopView realtime;
    AnaOfflineScopView offline;
};
