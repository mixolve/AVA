#pragma once
#include "../../shell/ModuleActions.h"
#include "Processor.h"
#include "ReaperSourceProvider.h"
#include "../../shell/Controls.h"
#include <array>
#include <cstdint>
#include <string>
#include <functional>
#include <vector>

class HeaderControlRow;
struct ModuleControlItem;
class LocalContinuousControl;
class ParameterField;
class LocalChoiceControl;
class ChoiceControl;
class PushControl;

namespace ava::modules::ana_module {
class AnalyzerWindow;
namespace snapshot_ui { class SnapshotsPanel; }
// A native ANA window belongs to the plugin instance, not its transient editor.
class WindowSession final : private juce::Timer {
public:
    WindowSession(std::shared_ptr<Processor>, const ava::host::TrackContext&, int instance, int band, int slot,
                  std::function<ava::HostSlotAssignmentResult(const juce::String&)> assignSlot);
    ~WindowSession() override;
    Processor* identity() const noexcept { return processor.get(); }
    void setOwner(juce::Component*);
    void retire();
    bool isRetired() const noexcept { return retired; }
    // False for a DOCK tile whose snapshot is gone.
    bool hasTile(const juce::String& id);
    void syncAnalyzerWindow(bool raise = false);
private:
    friend class View;
    void timerCallback() override;
    void ensureAnalyzer();
    void registerScreenset();
    void unregisterScreenset();
    static std::intptr_t screensetCallback(int, const char*, void*, void*, int);
    std::intptr_t handleScreenset(int, void*, int);
    using ScreensetUnregister = void (*)(char*);
    ScreensetUnregister screensetUnregister = nullptr;
    std::string screensetId;
    bool registeringScreenset = false;
    bool retired = false;
    const int screensetInstance, screensetBand, screensetSlot;
    std::function<ava::HostSlotAssignmentResult(const juce::String&)> assignSlot;
    bool isAnalyzerRequestedOpen() const;
    void setAnalyzerRequestedOpen(bool open);
    bool alwaysOnTop() const;
    std::shared_ptr<Processor> processor;
    const ava::host::TrackContext& hostContext;
    ReaperSourceProvider offline;
    std::unique_ptr<AnalyzerWindow> window;
    juce::Component::SafePointer<juce::Component> owner;
    juce::String caption = "ANA";
};
// Native AVA module rows. The standalone graph window is a separate component.
class View final : public ControlBlockComponent, private juce::Timer {
public:
    explicit View(std::shared_ptr<WindowSession>);
    ~View() override;
    Processor* identity() const noexcept { return session->isRetired() ? nullptr : processor.get(); }
    LocalContinuousControl* configure(juce::String caption, const ModuleActions& actions);
    void resized() override;
    int preferredHeight(int width) const;
    // Turns this view into a single DOCK tile; returns its faces, or nothing if it is unknown.
    // Two faces share a tile when a setting chooses between them.
    const std::vector<juce::Component*>& showOnlyTile(const juce::String& id);
private:
    enum Row : size_t { mainRow, freqRow, corrRow, mapRow, lvlsRow, scopRow, animRow, rowCount };
    using Predicate = std::function<bool()>;
    struct Setting {
        std::unique_ptr<ParameterField> field;
        Predicate visible, enabled;
    };
    ParameterField* addParameter(Row, const char* id, const juce::String& title,
                                 Predicate enabled = {}, Predicate visible = {},
                                 std::function<void()> changed = {});
    PushControl* addAction(Row, const juce::String&, std::function<void()>, Predicate enabled = {});
    LocalChoiceControl* addLocalChoice(Row, const juce::String&, const juce::StringArray&,
                                      std::function<void(int)>, Predicate enabled = {});
    void buildControls();
    std::unique_ptr<HeaderControlRow> topRow;
    std::vector<juce::Component*> rowControls(size_t row, std::vector<int>& spans) const;
    void refreshControls();
    void timerCallback() override;
    void ensureAnalyzer();
    void setAnalyzerRequestedOpen(bool open);
    void syncAnalyzerWindow(bool raise = false);
    void refreshWindowControls();
    void refreshAnalyzer();
    void settingsChanged();
    void showSnapshots();
    bool alwaysOnTop() const;
    bool isFrozen() const;
    void setFrozen(bool);
    std::shared_ptr<WindowSession> session;
    std::shared_ptr<Processor> processor;
    ReaperSourceProvider& offline;
    std::unique_ptr<AnalyzerWindow>& window;
    std::array<std::vector<Setting>, rowCount> fields;
    std::vector<std::unique_ptr<juce::Component>> groupedControls;
    std::vector<std::function<void()>> groupRefresh;
    std::vector<std::pair<ParameterField*, juce::Component*>> groupAnchors;
    std::vector<ParameterField*> groupedFields;
    void layoutSoloTile();
    std::vector<juce::Component*> soloTiles;
    std::array<std::unique_ptr<HeaderControlRow>, rowCount> rows;
    std::unique_ptr<snapshot_ui::SnapshotsPanel> snapshotsPanel;
    LocalChoiceControl* windowButton = nullptr;
    PushControl* snapshotsButton = nullptr;
    LocalChoiceControl* takeControl = nullptr;
    LocalChoiceControl* freezeControl = nullptr;
    LocalChoiceControl* topControl = nullptr;
    LocalChoiceControl* normControl = nullptr;
    ChoiceControl* firstGraphControl = nullptr;
    bool aofForced = false;
    juce::String caption = "ANA";
    int laidOutCorrMode = -1;
    bool laidOutMapNote = false, laidOutScopNote = false;
    size_t laidOutCrossovers = 0;
};
}
