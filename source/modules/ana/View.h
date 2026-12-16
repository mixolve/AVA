#pragma once
#include "Processor.h"
#include "ReaperSourceProvider.h"
#include "../../shell/Controls.h"
#include <array>
#include <functional>
#include <vector>

class HeaderControlRow;
class ParameterField;
class LocalChoiceControl;
class ChoiceControl;
class PushControl;

namespace ava::modules::ana_module {
class AnalyzerWindow;
namespace snapshot_ui { class SnapshotsPanel; }
// Native AVA module rows. The standalone graph window is a separate component.
class View final : public ControlBlockComponent, private juce::Timer {
public:
    View(std::shared_ptr<Processor>, const ava::host::TrackContext&);
    ~View() override;
    Processor* identity() const noexcept { return processor.get(); }
    void configure(juce::String caption, std::function<bool()> readBP, std::function<void()> toggleBP,
                   std::function<void()> copy, std::function<void()> paste);
    void resized() override;
    int preferredHeight(int width) const;
private:
    enum Row : size_t { mainRow, freqRow, mapRow, corrRow, lvlsRow, scopRow, animRow, rowCount };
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
    void refreshControls();
    void timerCallback() override;
    void ensureAnalyzer();
    bool isAnalyzerRequestedOpen() const;
    void setAnalyzerRequestedOpen(bool open);
    void syncAnalyzerWindow(bool raise = false);
    void openAnalyzer(juce::Component& owner, bool raise);
    void refreshWindowControls();
    void refreshAnalyzer();
    void settingsChanged();
    void showSnapshots();
    bool alwaysOnTop() const;
    bool isFrozen() const;
    void setFrozen(bool);
    std::shared_ptr<Processor> processor;
    const ava::host::TrackContext& hostContext;
    ReaperSourceProvider offline;
    std::array<std::vector<Setting>, rowCount> fields;
    std::array<std::unique_ptr<HeaderControlRow>, rowCount> rows;
    std::unique_ptr<AnalyzerWindow> window;
    std::unique_ptr<snapshot_ui::SnapshotsPanel> snapshotsPanel;
    PushControl* windowButton = nullptr;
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
};
}
