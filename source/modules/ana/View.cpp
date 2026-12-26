#include "View.h"
#include "../../shell/Editor.h"
#include "../../shell/AnaHostSlotTargets.h"
#include "../../shell/ParameterControl.h"
#include "../../shell/ChoiceControl.h"
#include "../../shell/UiFrameClock.h"
#include "../../shell/UiPaintCache.h"
#include "../../shell/Style.h"
#include "../../shell/ControlAppearance.h"
#include "../../shell/WindowMoveGesture.h"
#include <algorithm>
#include <optional>
#include <cstdint>
#include "WindowScreensetState.h"
#include "SubmoduleParameters.h"
#include "SpecMonitorMode.h"
#include "Controls.h"
#include "SpecView.h"
#include "ScopView.h"
#include "CorrView.h"
#include "LvlsView.h"
#include "Theme.h"
#include "ScopLayout.h"
#include "EditorMinimumWidth.h"
#include "NumericValueBox.h"
#include "AnimationOverlay.h"
#include "AnimationState.h"
#include "SnapshotsPanel.h"
#include <array>
#include "../../crossover/Page.h"
namespace ava::modules::ana_module {
namespace {
juce::String parameterHelp(const juce::String& id)
{
    static constexpr std::pair<const char*, const char*> hints[] {
        {"mode", "Live follows playback; offline analyses a captured take"},
        {"display", "Chooses which analyzer view is shown"},
        {"monitor", "Chooses which signal is shown, such as stereo, left/right or mid/side"},
        {"overall-monitor", "Channels shown in the unsplit waveform"},
        {"monitor-mode", "Chooses which channels this graph is built from"},
        {"compensation", "Compensation: aligns the picture with the sound"},
        {"kst", "Keep second take, to compare the two"},
        {"time", "How many milliseconds of audio the view spans"},
        {"note-length", "How long a stretch the view spans, as a note length"},
        {"time-base", "Time is set in milliseconds or as a note length"},
        {"freq-scale", "How frequencies are spaced along the axis"},
        {"palette", "Colour scheme of the spectrogram"},
        {"fft-size", "Larger size shows finer frequency detail but reacts more slowly"},
        {"fft-overlap", "How much analysis windows overlap. Higher updates more smoothly"},
        {"time-overlap", "How densely the spectrogram samples time. Higher gives more detail"},
        {"avg-time", "Averages the spectrum over this time to calm its movement"},
        {"smoothing", "Evens out neighbouring frequencies for a cleaner curve"},
        {"slope", "Tilts the picture so that highs or lows are easier to read"},
        {"range-high", "Loudest level shown"},
        {"range-low", "Quietest level shown"},
        {"hi-quality", "High quality rendering, more CPU"},
        {"left-to-right", "Draws new audio from the left side towards the right"},
        {"split-view", "Gives each channel of the pair its own plot"},
        {"filled", "Fills the area under the graph line"},
        {"graph-2", "Shows or hides the second graph"},
        {"graph-1-type", "What the first graph shows"},
        {"graph-2-type", "What the second graph shows"},
        {"graph-1-color", "Colour of the first graph"},
        {"graph-2-color", "Colour of the second graph"},
        {"graph-opacity", "How solid or see-through the graph is"},
        {"anti-alias", "Draws smoother graph lines"},
        {"clear-on-play", "Clear when playback starts"},
        {"reset-click", "Lets you reset the display by clicking it"},
        {"zoom-horiz", "Shows or hides the horizontal zoom bar"},
        {"zoom-vert", "Vertical zoom bar"},
        {"ro-horiz", "Shows or hides the values along the horizontal axis"},
        {"ro-vert", "Vertical axis readouts"},
        {"cur-hzr", "Cursor horizontal value"},
        {"cur-vert", "Cursor vertical value"},
        {"cur-note", "Cursor musical note"},
        {"cross-count", "Crossover split point count"},
        {"opacity", "How solid or see-through the waveform is"},
        {"tools", "Shows or hides the waveform tools"},
        {"rms-window", "RMS window: averaging time"},
        {"peak-hold", "Peak hold time"},
        {"readout-interval", "Readout interval of the meters"},
    };
    const auto key = id.containsChar('/') ? id.fromLastOccurrenceOf("/", false, false) : id;
    if (id == "corr/mode") return "Chooses how the stereo correlation is shown";
    if (id == "unit/main/monitor") return "Chooses what you hear while in offline mode";
    if (id == "lvls/peak-rms/range-high") return "Top of the peak and RMS meter scale, in dB";
    if (id == "lvls/peak-rms/range-low") return "Bottom of the peak and RMS meter scale, in dB";
    if (id.startsWith("lvls/") && key == "range-high") return "Top of the loudness meter scale, in LUFS";
    if (id.startsWith("lvls/") && key == "range-low") return "Bottom of the loudness meter scale, in LUFS";
    if (key.startsWith("cross-") && key != "cross-count") return "Frequency of this split point";
    if (key == "visible") return "Shows or hides this group of meter readings";
    for (const auto& [name, description] : hints)
        if (key == name) return description;
    return {};
}

// A two row tile; its third row is in the menu cell, after a click on the name.
class AnaRowsControl final : public juce::Component, public MenuSource
{
public:
    explicit AnaRowsControl(juce::String name) : caption(std::move(name))
    {
        setName(caption);
        getProperties().set("anaRangeActivityTile", true);
        getProperties().set("framedTile", true); // casts the common tile shadow
        getProperties().set("tileRows", 2);
        addAndMakeVisible(nameButton);
    }
    void paint(juce::Graphics& g) override
    {
        ava::manual_text::Scope manualText(*this, {}, false, ava::manual_text::isSingleCell(*this));
        ControlAppearance style;
        style.paint(g, getLocalBounds(), this);
    }
    std::vector<juce::Button*> getMenuButtons() override
    {
        std::vector<juce::Button*> result;
        for (auto* item : bottom)
            if (auto* button = dynamic_cast<juce::Button*>(item)) result.push_back(button);
        return result;
    }
    std::vector<ParameterField*> getMenuFields() override
    {
        std::vector<ParameterField*> result;
        for (auto* item : bottom)
            if (auto* value = dynamic_cast<ParameterField*>(item)) result.push_back(value);
        return result;
    }
    void showMenu()
    {
        if (bottom.empty()) return;
        if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
            editor->showControlMenu(static_cast<juce::Component&>(*this));
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced(controlEdgeInset);
        const int h = controlContentRowHeight(getHeight());
        const auto header = area.removeFromTop(h);
        if (headerAccessory != nullptr) headerAccessory->setBounds(controlStripCell(header, 1, 2));
        nameButton.setVisible(headerAndMiddle == nullptr);
        nameButton.setBounds(headerAccessory != nullptr ? controlStripCell(header, 0, 2) : header);
        const auto layoutRow = [&](const std::vector<juce::Component*>& row, juce::Rectangle<int> line)
        {
            for (size_t i = 0; i < row.size(); ++i)
            {
               #if JUCE_DEBUG
                // Keep split-row captions consistent across all ANA modes.
                if (row.size() == 2 || row.size() == 3)
                    if (auto* button = dynamic_cast<InternalControlButton*>(row[i]))
                        jassert(button->getButtonText().length() == (row.size() == 2 ? 3 : 2)
                            || button->getButtonText() == "ON" || button->getButtonText() == "OFF");
               #endif
                row[i]->setBounds(controlStripCell(line, int(i), int(row.size())));
            }
        };
        area.removeFromTop(controlInnerGap);
        const auto middleBounds = area.removeFromTop(h);
        if (headerAndMiddle != nullptr) headerAndMiddle->setBounds(header.getUnion(middleBounds));
        else layoutRow(middle, middleBounds);
        for (auto* item : bottom) item->setBounds({}); // in the menu cell
    }
    juce::Component* headerAndMiddle = nullptr;
    juce::Component* headerAccessory = nullptr;
    std::vector<juce::Component*> middle, bottom;
    std::vector<std::unique_ptr<InternalControlButton>> buttons;
private:
    juce::String caption;
    ControlName nameButton {*this, caption, [this] { showMenu(); }};
};
// Layout taken from ANA/shell/EditorGeometry.cpp. Use the original graph views,
// control dimensions, background and reserved UD overlay, not a new graph renderer.
class AnalyzerContent final : public juce::Component, public HostSlotAssignmentScope {
public:
    ava::HostSlotAssignmentResult assignHostSlot(const juce::String& id) override
    { return slotAssignment ? slotAssignment(id) : ava::HostSlotAssignmentResult::unchanged; }
    std::function<ava::HostSlotAssignmentResult(const juce::String&)> slotAssignment;
    AnalyzerContent(Processor& p, std::function<void()> showSettings, std::function<ava::HostSlotAssignmentResult(const juce::String&)> assignSlot)
        : slotAssignment(std::move(assignSlot)), spec(p), scop(p), corr(p), lvls(p), processor(p) {
        setName("editor"); getProperties().set("emptyEditorBackground",true);
        for (auto* c: views()) addChildComponent(*c);
        updateButton.setTextHorizontalInset(2);
        updateButton.setComponentID("update-settings");
        updateButton.getProperties().set("passiveStatusIndicator", true);
        updateButton.setInteractionEnabled(false);
        updateButton.setInterceptsMouseClicks(false, false);
        showSettingsAction = std::move(showSettings);
        addChildComponent(updateButton);
        animationBackdrop.setOpaque(true);
        animationBackdrop.setInterceptsMouseClicks(false, false);
        addChildComponent(animationBackdrop);
        sync();
        displayFrame.start();
    }
    void paint(juce::Graphics& g) override { g.fillAll(ana::ui::windowBackground); }
    void paintOverChildren(juce::Graphics& g) override {
        paintShadows(g);
        AnaNumericValueBox::paintRangeIndicators(g,*this); g.setColour(ana::ui::background); g.drawRect(getLocalBounds(),2);
    }
    void resized() override {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        const auto area=getLocalBounds().reduced(ana::ui::gap.pixels());
        auto scopBounds=area; scopBounds.setTop(area.getY()-ana::ui::gap.pixels()); scopBounds.setBottom(getHeight());
        const auto w=ana::ui::controlHeight;
        for(auto* c:views()) {
            const auto top=c==&scop ? scopBounds.getY():area.getY();
            c->getProperties().set("topLeftOverlayWidth", offline ? w+ana::ui::gap.pixels() : 0);
            c->getProperties().set("topLeftOverlayBottom", offline ? area.getY()+w-top : 0);
            c->setBounds(c==&scop ? scopBounds:area); c->resized();
        }
        updateButton.setBounds(area.getX(),area.getY(),w,w); updateButton.toFront(false);
        animationBackdrop.setBounds(getLocalBounds().reduced(2));
        if (animationOverlay)
        {
            animationOverlay->setBounds(animationBackdrop.getBounds());
            if (animationOverlay->isVisible()) { animationBackdrop.toFront(false); animationOverlay->toFront(false); }
        }
    }
    void sync() {
        const auto page=processor.getAnalyzerPageState(); const bool off=processor.isOfflineMode();
        if (!initialized || page!=activePage || off!=offline || map!=processor.isSpecMapView()) {
            initialized=true; activePage=page; offline=off; map=processor.isSpecMapView();
            updateButton.setVisible(off);
            scop.refreshMode(); spec.refreshMode(); corr.refreshMode();
            scop.setVisible(page==ana::AnalyzerPage::scop); spec.setVisible(page==ana::AnalyzerPage::spec);
            corr.setVisible(page==ana::AnalyzerPage::corr); lvls.setVisible(page==ana::AnalyzerPage::lvls);
            resized(); repaint();
        }
        // A FULL edit may originate in DOCK, host automation or a restored
        // state, without a callback to this View. Synchronize the active graph.
        if (page == ana::AnalyzerPage::scop) scop.syncFullSourceView();
    }
    void refreshSettings() { scop.refreshDisplaySettings(); resized(); repaint(); }
    void suspendAnimation()
    {
        if (animationOverlay && animationOverlay->isVisible()) animationOverlay->setActive(false);
        animationBackdrop.setVisible(false);
        pausedSince = -1.0;
        transportState = -1;
    }
    void setTransportState(int state) noexcept { transportState = state; }
    void syncAnimation(int transport)
    {
        animation::loadAnimationSettings(*animationSettings, processor.getParameters());
        const bool active = processor.isParameterEnabled(animation::screensaverId);
        bool shouldShow = active;
        if (automaticPause && !active) { automaticPause = false; dismissed = true; }
        const bool pauseMode = animationSettings->playOnPause.load();
        if (pauseMode && transport == 0)
        {
            const auto now = juce::Time::getMillisecondCounterHiRes();
            if (pausedSince < 0.0) pausedSince = now;
            if (!dismissed && !active && now - pausedSince >= animationSettings->pauseDelayMs.load())
            {
                shouldShow = true;
                automaticPause = true;
            }
        }
        else
        {
            pausedSince = -1.0;
            if (automaticPause || (pauseMode && transport == 1 && active)) shouldShow = false;
            automaticPause = false;
            dismissed = false;
        }
        if (shouldShow != active) processor.setPlainParameter(animation::screensaverId, shouldShow ? 1.0f : 0.0f);
        if (shouldShow == (animationOverlay && animationOverlay->isVisible())) return;
        if (shouldShow && !animationOverlay)
        {
            animationOverlay = std::make_unique<animation::AnimationOverlay>(animationSettings);
            animationOverlay->onClose = [this] {
                processor.setPlainParameter(animation::screensaverId, 0.0f);
                if (automaticPause) { automaticPause = false; dismissed = true; }
                suspendAnimation();
            };
            animationOverlay->onSettingsRequested = showSettingsAction;
            addChildComponent(*animationOverlay);
            animationOverlay->setBounds(getLocalBounds().reduced(2));
        }
        animationBackdrop.setVisible(shouldShow);
        if (shouldShow) { animationBackdrop.toFront(false); animationOverlay->toFront(false); }
        if (animationOverlay) animationOverlay->setActive(shouldShow);
        repaint();
    }
    void setProgress(int progress)
    {
        if (!processor.isOfflineMode()) return;
        const auto text = progress >= 100 ? juce::String("UD")
            : progress < 0 ? juce::String("ER") : juce::String(progress).paddedLeft('0', 2);
        if (updateButton.getButtonText() != text) updateButton.setButtonText(text);
    }
    AnaSpecView spec;
    AnaScopView scop;
    AnaCorrView corr;
    AnaLvlsView lvls;
private:
    // The soft shadow of the plugin controls, in the gaps between the controls only.
    // Fields that can only be read cast none.
    void paintShadows(juce::Graphics& g)
    {
        if (animationBackdrop.isVisible()) return;
        std::vector<juce::Rectangle<int>> frames, covers;
        const auto add = [&](const juce::Component& item, bool clickable)
        {
            const auto frame = getLocalArea(&item, item.getLocalBounds());
            if (!frame.isEmpty()) (clickable ? frames : covers).push_back(frame);
        };
        const auto visit = [&](const auto& self, const juce::Component& item) -> void
        {
            if (!item.isVisible()) return;
            if (const auto* label = dynamic_cast<const AnaEllipsisLabel*>(&item))
            {
                if (!label->isBlank()) add(item, label->isEditable());
                return;
            }
            if (dynamic_cast<const AnaControlButton*>(&item) != nullptr
                || dynamic_cast<const AnaNumericValueBox*>(&item) != nullptr
                || dynamic_cast<const AnaRangeSlider*>(&item) != nullptr
                || dynamic_cast<const juce::Slider*>(&item) != nullptr)
            {
                add(item, !bool(item.getProperties()["passiveStatusIndicator"]));
                return;
            }
            for (const auto* child : item.getChildren()) self(self, *child);
        };
        for (const auto* child : getChildren()) visit(visit, *child);
        if (lvls.isVisible())
            for (const auto& box : lvls.getPaintedBoxes())
                covers.push_back(getLocalArea(&lvls, box));
        if (frames.empty()) return;
        const auto paintAll = [&](juce::Graphics& target)
        {
            juce::RectangleList<int> gaps(getLocalBounds());
            for (const auto& frame : frames) gaps.subtract(frame);
            for (const auto& cover : covers) gaps.subtract(cover);
            const juce::Graphics::ScopedSaveState saved(target);
            if (!target.reduceClipRegion(gaps)) return;
            for (const auto& frame : frames) ava::ui_svg::paintControlFrameShadow(target, frame);
        };
        // The graphs repaint on every frame, the layout does not: keep all shadows in one image.
        const auto size = ava::ui_paint_cache::physicalSize(g, getLocalBounds());
        if (!size.usable()) { shadowImage = {}; paintAll(g); return; }
        if (!shadowImage.isValid() || size.key() != shadowSize || frames != shadowFrames || covers != shadowCovers)
        {
            shadowImage = ava::ui_paint_cache::render(size, getLocalBounds(),
                [&](juce::Graphics& target, juce::Rectangle<int>) { paintAll(target); });
            shadowSize = size.key();
            shadowFrames = std::move(frames);
            shadowCovers = std::move(covers);
        }
        if (shadowImage.isValid()) ava::ui_paint_cache::draw(g, shadowImage, getLocalBounds(), size);
    }
    juce::Image shadowImage;
    ava::ui_paint_cache::Size::Key shadowSize {};
    std::vector<juce::Rectangle<int>> shadowFrames, shadowCovers;
    std::array<juce::Component*,4> views() { return {&scop,&spec,&corr,&lvls}; }
    Processor& processor;
    AnaControlButton updateButton { "UD" };
    std::function<void()> showSettingsAction;
    animation::AnimationBackdrop animationBackdrop;
    std::shared_ptr<animation::AnimationSettings> animationSettings = std::make_shared<animation::AnimationSettings>();
    std::unique_ptr<animation::AnimationOverlay> animationOverlay;
    double pausedSince = -1.0;
    bool automaticPause = false, dismissed = false;
    bool initialized=false,offline=false,map=false;
    ana::AnalyzerPage activePage=ana::AnalyzerPage::spec;
    int transportState = -1;
    ava::ui_frame::Task displayFrame { *this, [this] {
        if (!isShowing()) return;
        sync();
        const auto transport = transportState >= 0 ? transportState : processor.getHostTransportState();
        syncAnimation(transport);
    } };
};

// JUCE continues to handle the actual drag and its constraints. Apply the
// original ANA snap algorithm only during a user edge/corner resize.
class ScreenSnapConstrainer final : public juce::ComponentBoundsConstrainer
{
public:
    std::function<void()> onStart, onEnd;
    void resizeStart() override { targets = window_geometry::getScreenSnapTargets(); if (onStart) onStart(); }
    void resizeEnd() override { targets.clear(); if (onEnd) onEnd(); }
    void checkBounds(juce::Rectangle<int>& bounds, const juce::Rectangle<int>& previousBounds,
                     const juce::Rectangle<int>& limits, bool top, bool left, bool bottom, bool right) override
    {
        // Shift keeps the shape of the AVA window, so screenshots of both match.
        // Screen snapping would break the shape, so it waits for a free resize.
        const bool locked = juce::ModifierKeys::getCurrentModifiers().isShiftDown();
        setFixedAspectRatio(locked ? double(getExpandedEditorWidth()) / expandedHeightForRows(editorRows) : 0.0);
        juce::ComponentBoundsConstrainer::checkBounds(bounds, previousBounds, limits, top, left, bottom, right);
        if (locked || targets.empty() || !(top || left || bottom || right)) return;
        const auto snapped = window_geometry::snapResize(window_geometry::toSnapBounds(bounds), targets,
            { left, top, right, bottom },
            { getMinimumWidth(), getMinimumHeight(), getMaximumWidth(), getMaximumHeight() });
        bounds = { snapped.x, snapped.y, snapped.width, snapped.height };
    }
private:
    std::vector<window_geometry::SnapTarget> targets;
};

// The desktop peer has no title bar or JUCE window decoration. Resize hit
// targets overlay the existing content, so they never consume layout space.
class InvisibleResizeBorder final : public juce::ResizableBorderComponent
{
public:
    InvisibleResizeBorder(juce::Component& target, juce::ComponentBoundsConstrainer& constrainer)
        : juce::ResizableBorderComponent(&target, &constrainer)
    {
        setBorderThickness(juce::BorderSize<int>(ana::ui::resizeHandleThickness));
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
    }
    void paint(juce::Graphics&) override {}
};

class BorderlessWindow : public juce::Component, private juce::Timer
{
public:
    explicit BorderlessWindow(const juce::String& title)
        : juce::Component(title),
          moveGesture(dragHandle, *this, [] { return true; },
                      [this](juce::Point<int> start) { nativeMoveFinished(start); }),
          resizeBorder(*this, constrainer)
    {
        setVisible(false);
        setOpaque(true);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        dragHandle.setName("window-drag-handle");
        dragHandle.setWantsKeyboardFocus(false);
        dragHandle.setMouseClickGrabsKeyboardFocus(false);
        addAndMakeVisible(dragHandle);
        addAndMakeVisible(resizeBorder);
        addMouseListener(this, true);
        constrainer.onStart = [this] { nativeResizeStarted(); };
        constrainer.onEnd = [this] { nativeResizeFinished(); };
    }
    ~BorderlessWindow() override
    {
        stopTimer();
        removeMouseListener(this);
        if (isOnDesktop()) removeFromDesktop();
    }
    void paint(juce::Graphics& g) override { g.fillAll(ana::ui::windowBackground); }
    void showWindow(juce::Component* editor, bool alwaysOnTop, bool raise)
    {
        owner = editor;
        pinned = alwaysOnTop;
        if (!isOnDesktop()) addToDesktop(0);
        setVisible(true);
        if (raise) toFront(false);
        syncWindowLevel(raise);
        startTimer(16);
        returnKeyboardFocus();
    }
    void setOwner(juce::Component* editor) { owner = editor; }
    void setHostFocusTarget(std::function<void*()> target) { hostFocusTarget = std::move(target); }
    void setPinned(bool shouldPin)
    {
        const bool changed = pinned != shouldPin;
        pinned = shouldPin;
        syncWindowLevel(changed && pinned);
    }
    void syncWindowLevel(bool raise = false)
    {
        if (isOnDesktop() && isVisible())
            window_geometry::syncAuxiliaryWindow(*this, owner.getComponent(), pinned, raise);
    }
    void mouseDown(const juce::MouseEvent&) override { syncWindowLevel(true); }
    void mouseUp(const juce::MouseEvent&) override
    {
        // Mouse-up listeners can run before a label opens its text editor.
        // Defer the handoff until the complete gesture has been processed.
        juce::MessageManager::callAsync([safe = juce::Component::SafePointer<BorderlessWindow>(this)]
        {
            if (safe != nullptr) safe->returnKeyboardFocus();
        });
    }
    void visibilityChanged() override
    {
        if (!isVisible()) stopTimer();
        else if (isOnDesktop()) startTimer(16);
    }
protected:
    virtual void syncWindowPosition() {}
    virtual void nativeMoveFinished(juce::Point<int>) {}
    virtual void nativeResizeStarted() {}
    virtual void nativeResizeFinished() {}
    void setWindowLimits(int minWidth, int minHeight, int maxWidth, int maxHeight)
    {
        constrainer.setSizeLimits(minWidth, minHeight, maxWidth, maxHeight);
    }
    void layoutHitTargets()
    {
        // Use ANA's existing eight-pixel top gap. The outer four pixels
        // are resize targets; the remaining gap is the AVA move gesture.
        dragHandle.setBounds(getLocalBounds().withHeight(ana::ui::gap.pixels()));
        dragHandle.toFront(false);
        resizeBorder.setBounds(getLocalBounds());
        resizeBorder.toFront(false);
    }
private:
    void timerCallback() override { syncWindowPosition(); returnKeyboardFocus(); }
    void returnKeyboardFocus()
    {
        auto* target = owner.getComponent();
        auto* peer = getPeer();
        if (!isShowing() || peer == nullptr) return;
        // Preserve mouse capture and local text/modal input. All other keys
        // belong to the same host-attached editor as before opening ANA.
        if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;
        if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
            if (isParentOf(focused) && dynamic_cast<juce::TextEditor*>(focused) != nullptr) return;
        if (auto* modal = juce::Component::getCurrentlyModalComponent())
            if (modal == this || isParentOf(modal)) return;
        if (target != nullptr && target->isShowing() && target->getPeer() != nullptr)
            window_geometry::returnAuxiliaryKeyboardFocus(*this, *target, pinned);
        else if (peer->isFocused() && hostFocusTarget)
            window_geometry::returnAuxiliaryKeyboardFocusToHost(*this, hostFocusTarget(), pinned);
    }
    juce::Component::SafePointer<juce::Component> owner;
    std::function<void*()> hostFocusTarget;
    bool pinned = false;
    ScreenSnapConstrainer constrainer;
    juce::Component dragHandle;
    WindowMoveGesture moveGesture;
    InvisibleResizeBorder resizeBorder;
};
}
namespace {
using Position = juce::Point<int>;
using Size = juce::Point<int>;
struct AnalyzerPlacement
{
    std::optional<Position> position;
    Size size;
    bool operator==(const AnalyzerPlacement& other) const { return position == other.position && size == other.size; }
    bool operator!=(const AnalyzerPlacement& other) const { return !(*this == other); }
};
constexpr int maxWindowSize = 32768;
Size boundedSize(Size size)
{
    return {juce::jlimit(ana::ui::minimumMainEditorWidth(), maxWindowSize, size.x),
            juce::jlimit(ana::scop::minimumEditorHeightForBands(ana::scop::minimumRealtimeBandHeight), maxWindowSize, size.y)};
}
std::optional<int> parseCoordinate(const juce::String& text)
{
    const auto n = text.getLargeIntValue();
    if (n < -1000000 || n > 1000000 || juce::String(n) != text) return std::nullopt;
    return int(n);
}
AnalyzerPlacement savedPlacement(const Processor& processor)
{
    const auto& state = processor.getParameters().state;
    AnalyzerPlacement result {std::nullopt, boundedSize({0, 0})};
    const auto parts = juce::StringArray::fromTokens(state.getProperty(Processor::editorBoundsStateKey).toString(), ",", "");
    if (parts.size() == 4)
    {
        const auto x = parseCoordinate(parts[0]), y = parseCoordinate(parts[1]);
        const auto w = parseCoordinate(parts[2]), h = parseCoordinate(parts[3]);
        if (x && y && w && h && *w > 0 && *h > 0)
            return {Position {*x, *y}, boundedSize({*w, *h})};
    }
    if (parts.size() == 2)
    {
        const auto w = parseCoordinate(parts[0]), h = parseCoordinate(parts[1]);
        if (w && h && *w > 0 && *h > 0) result.size = boundedSize({*w, *h});
    }
    return result;
}
void storePlacement(Processor& processor, const AnalyzerPlacement& placement)
{
    const auto size = boundedSize(placement.size);
    auto bounds = juce::String(size.x) + "," + juce::String(size.y);
    if (placement.position)
        bounds = juce::String(placement.position->x) + "," + juce::String(placement.position->y) + "," + bounds;
    processor.getParameters().state.setProperty(Processor::editorBoundsStateKey, bounds, nullptr);
}
}

class AnalyzerWindow final : public BorderlessWindow {
public:
    AnalyzerWindow(Processor& p, std::function<void()> showSettings, std::function<ava::HostSlotAssignmentResult(const juce::String&)> assignSlot)
        : BorderlessWindow("ANA"), content(p, std::move(showSettings), std::move(assignSlot)), processor(p), observed(savedPlacement(p))
    {
        addAndMakeVisible(content);
        const auto minimum = boundedSize({0, 0});
        setWindowLimits(minimum.x, minimum.y, maxWindowSize, maxWindowSize);
        centreWithSize(observed.size.x, observed.size.y);
    }
    ~AnalyzerWindow() override
    {
        finishGeometryGesture();
        content.suspendAnimation();
        if (isOnDesktop()) removeFromDesktop();
    }
    void showWindow(juce::Component* owner, bool pinned, bool raise)
    {
        const juce::ScopedValueSetter<bool> guard(restoringGeometry, true);
        gestureStart.reset();
        observed = savedPlacement(processor);
        setSize(observed.size.x, observed.size.y);
        if (observed.position && !isOnDesktop())
            setTopLeftPosition(reachablePosition(*observed.position, observed.size));
        BorderlessWindow::showWindow(owner, pinned, raise);
        applySavedPlacement();
        pendingInitialPlacement = true;
    }
    void resized() override
    {
        content.setBounds(getLocalBounds());
        layoutHitTargets();
    }
    AnalyzerPlacement currentPlacement() const
    {
        auto& self = const_cast<AnalyzerWindow&>(*this);
        return {window_geometry::getBounds(self).getPosition(), {getWidth(), getHeight()}};
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        beginGeometryGesture();
        BorderlessWindow::mouseDown(event);
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        finishGeometryGesture();
        BorderlessWindow::mouseUp(event);
    }
    void closeButtonPressed() { finishGeometryGesture(); content.suspendAnimation(); setVisible(false); }
    void restoreGeometryFromState()
    {
        gestureStart.reset();
        observed = savedPlacement(processor);
        applySavedPlacement();
        pendingInitialPlacement = true;
    }
    AnalyzerContent content;
private:
    Position reachablePosition(Position position, Size size) const
    {
        const auto screens = window_geometry::getScreenSnapTargets();
        const auto width = juce::jmax(1, size.x);
        const auto height = juce::jmax(1, ana::ui::gap.pixels());
        const juce::Rectangle<int> handle(position.x, position.y, width, height);
        const bool reachable = std::any_of(screens.begin(), screens.end(), [&](const auto& screen)
        {
            const auto& b = screen.bounds;
            const auto visible = handle.getIntersection({b.x, b.y, b.width, b.height});
            return visible.getWidth() >= juce::jmin(32, width) && visible.getHeight() > 0;
        });
        if (!screens.empty() && !reachable)
        {
            const auto& b = screens.front().bounds;
            position = {b.x + juce::jmax(0, (b.width - width) / 2),
                        b.y + juce::jmax(0, (b.height - size.y) / 2)};
        }
        return position;
    }
    void applySavedPlacement()
    {
        const juce::ScopedValueSetter<bool> guard(restoringGeometry, true);
        setSize(observed.size.x, observed.size.y);
        if (observed.position)
        {
            const auto position = reachablePosition(*observed.position, observed.size);
            if (getPeer() != nullptr) window_geometry::setPosition(*this, position);
            else setTopLeftPosition(position);
        }
    }
    void beginGeometryGesture()
    {
        if (restoringGeometry || !isShowing() || getPeer() == nullptr || gestureStart) return;
        pendingInitialPlacement = false;
        gestureStart = currentPlacement();
    }
    void nativeResizeStarted() override { beginGeometryGesture(); }
    void nativeResizeFinished() override { finishGeometryGesture(); }
    void nativeMoveFinished(Position start) override
    {
        if (pendingInitialPlacement) return;
        const auto before = gestureStart.value_or(AnalyzerPlacement {start, {getWidth(), getHeight()}});
        gestureStart.reset();
        commitGeometry(before);
    }
    void finishGeometryGesture()
    {
        if (!gestureStart) return;
        const auto start = *gestureStart;
        gestureStart.reset();
        commitGeometry(start);
    }
    void commitGeometry(const AnalyzerPlacement& start)
    {
        if (restoringGeometry || !isOnDesktop() || getPeer() == nullptr || savedPlacement(processor) != observed) return;
        const auto placement = currentPlacement();
        if (placement == start || placement == observed) return;
        storePlacement(processor, placement);
        observed = savedPlacement(processor);
    }
    void syncWindowPosition() override
    {
        if (restoringGeometry || !isShowing() || getPeer() == nullptr) return;
        const auto incoming = savedPlacement(processor);
        if (incoming != observed)
        {
            gestureStart.reset();
            observed = incoming;
            pendingInitialPlacement = true;
        }
        if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;
        if (pendingInitialPlacement)
        {
            pendingInitialPlacement = false;
            applySavedPlacement();
            // Persist even the initial centred frame, so a project saved
            // without a manual resize still has a complete window placement.
            if (!observed.position)
            {
                storePlacement(processor, currentPlacement());
                observed = savedPlacement(processor);
            }
        }
        finishGeometryGesture();
    }
    Processor& processor;
    AnalyzerPlacement observed;
    std::optional<AnalyzerPlacement> gestureStart;
    bool restoringGeometry = false;
    bool pendingInitialPlacement = false;
};

WindowSession::WindowSession(std::shared_ptr<Processor> p, const ava::host::TrackContext& host, int instance, int band, int slot, std::function<ava::HostSlotAssignmentResult(const juce::String&)> assignSlotIn)
    : screensetInstance(instance), screensetBand(band), screensetSlot(slot), assignSlot(std::move(assignSlotIn)), processor(std::move(p)), hostContext(host), offline(host)
{
    processor->setOfflineProvider(&offline);
    startTimerHz(15);
}
WindowSession::~WindowSession()
{
    retire();
    window.reset();
}
void WindowSession::retire()
{
    if (retired) return;
    retired = true;
    stopTimer();
    unregisterScreenset();
    if (window) window->closeButtonPressed();
    processor->setOfflineProvider(nullptr);
    offline.stop();
}

View::View(std::shared_ptr<WindowSession> s)
    : session(std::move(s)), processor(session->processor), offline(session->offline), window(session->window)
{
    setOpaque(false);
    getProperties().set("anaDockControl", true);
    const std::array<const char*, rowCount> names { "ANA", "FREQ", "CORR", "MAP", "LVLS", "SCOP", "ANIM" };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i] = std::make_unique<HeaderControlRow>(*this);
        rows[i]->attach("ana-" + juce::String(names[i]).toLowerCase(), true, i == mainRow);
        rows[i]->setScrollLabel(names[i]);
        rows[i]->useViewportScroll();
    }
    topRow = std::make_unique<HeaderControlRow>(*this);
    topRow->attach("ana-top");
    topRow->setScrollLabel("MAIN");
    topRow->useViewportScroll();
    buildControls();
    // Stable identities let the DOCK rebuild a tile without its source page.
    for (const auto& [anchor, group] : groupAnchors)
    {
        size_t row = 0;
        for (size_t i = 0; i < fields.size(); ++i)
            for (const auto& setting : fields[i])
                if (setting.field.get() == anchor) row = i;
        juce::String id = anchor->getName();
        if (auto* number = dynamic_cast<ParameterControl*>(anchor)) id = number->getParameterId();
        else if (auto* choice = dynamic_cast<ChoiceControl*>(anchor)) id = choice->getParameterId();
        group->setComponentID("ana-tile-" + juce::String(int(row)) + "-" + id);
        group->getProperties().set("anaTile", true);
    }
    // Lists and buttons without a parameter, and controls with their own menu, dock the same way.
    for (size_t i = 0; i < fields.size(); ++i)
        for (const auto& setting : fields[i])
        {
            auto& field = *setting.field;
            const auto listed = [&field](const auto& list) { return std::find(list.begin(), list.end(), &field) != list.end(); };
            if (listed(groupedFields) || std::any_of(groupAnchors.begin(), groupAnchors.end(),
                    [&field](const auto& item) { return item.first == &field; })) continue;
            const auto* number = dynamic_cast<ParameterControl*>(&field);
            const auto* choice = dynamic_cast<ChoiceControl*>(&field);
            const bool bound = number != nullptr || choice != nullptr;
            if (bound && field.getLinkedMenuValues().empty() && field.getMenuItems().empty()) continue;
            if (field.getComponentID().isEmpty())
                field.setComponentID("ana-tile-" + juce::String(int(i)) + "-"
                    + (number != nullptr ? number->getParameterId() : choice->getParameterId()));
            field.getProperties().set("anaTile", true);
        }
    // Every tile is two rows high.
    const auto twoRows = [](juce::Component& tile)
    {
        tile.getProperties().set("tileRows", 2);
        tile.getProperties().set("menuOnlyFooter", true);
    };
    for (const auto& row : fields)
        for (const auto& setting : row)
            if (std::find(groupedFields.begin(), groupedFields.end(), setting.field.get()) == groupedFields.end())
                twoRows(*setting.field);
    for (size_t i = 0; i < rows.size(); ++i)
        if (i != mainRow)
            if (auto* header = rows[i]->getScrollControl()) twoRows(*header);
    if (auto* header = topRow->getScrollControl()) twoRows(*header);
    refreshControls();
    startTimerHz(15);
}

View::~View()
{
    stopTimer();
    if (snapshotsPanel)
        if (auto* editor = snapshotsPanel->findParentComponentOfClass<AvaAudioProcessorEditor>())
            editor->detachAnaSnapshotsPage(snapshotsPanel.get());
    snapshotsPanel.reset();
}

ParameterField* View::addParameter(Row row, const char* id, const juce::String& title,
                                  Predicate enabled, Predicate visible, std::function<void()> changed)
{
    auto& state = processor->getParameters();
    auto* parameter = state.getParameter(id);
    jassert(parameter != nullptr);
    if (parameter == nullptr) return nullptr;
    // Use the same concrete AVA fields as DYN / CHAIN, attached to this ANA's APVTS.
    std::unique_ptr<ParameterField> field;
    auto callback = [this, onChanged = std::move(changed)]
    {
        if (onChanged) onChanged();
        settingsChanged();
    };
    if (dynamic_cast<juce::AudioParameterChoice*>(parameter) != nullptr)
    {
        auto control = std::make_unique<ChoiceControl>(state, id, title);
        control->onValueChanged = std::move(callback);
        field = std::move(control);
    }
    else
    {
        const auto interval = parameter->getNormalisableRange().interval;
        const int decimals = interval >= 1.0f ? 0 : interval >= 0.1f ? 1 : interval >= 0.01f ? 2 : 3;
        auto control = std::make_unique<ParameterControl>(state, id, title, decimals);
        control->onValueChanged = std::move(callback);
        field = std::move(control);
    }
    field->getProperties().set("anaHostSlotTarget",
        ava::ana_host_slot_targets::make(size_t(session->screensetBand), session->screensetSlot, id));
    field->setName(title.toLowerCase());
    if (const auto help = parameterHelp(id); help.isNotEmpty())
        field->getProperties().set("controlHelp", help);
    auto* result = field.get();
    fields[row].push_back({std::move(field), std::move(visible), std::move(enabled)});
    return result;
}

PushControl* View::addAction(Row row, const juce::String& title, std::function<void()> action, Predicate enabled)
{
    auto field = std::make_unique<PushControl>(title, false);
    field->setName(title.toLowerCase());
    field->setComponentID("ana-" + title.toLowerCase().replaceCharacter(' ', '-'));
    field->setBypassIndicatorVisible(false);
    field->onTrigger = std::move(action);
    auto* result = field.get();
    fields[row].push_back({std::move(field), {}, std::move(enabled)});
    return result;
}

LocalChoiceControl* View::addLocalChoice(Row row, const juce::String& title, const juce::StringArray& choices,
                                        std::function<void(int)> action, Predicate enabled)
{
    auto field = std::make_unique<LocalChoiceControl>(title, choices, 0);
    field->setName(title.toLowerCase());
    field->setComponentID("ana-" + title.toLowerCase().replaceCharacter(' ', '-'));
    field->setBypassIndicatorVisible(false);
    auto* result = field.get();
    field->onValueChanged = [result, onAction = std::move(action)] { onAction(result->getSelectedChoiceIndex()); };
    fields[row].push_back({std::move(field), {}, std::move(enabled)});
    return result;
}

void View::buildControls()
{
    using P = Processor;
    const auto realtime = [this] { return !processor->isOfflineMode(); };
    const auto offlineReady = [this] { return processor->isOfflineMode() && offline.isAvailable(); };
    const auto trackTake = [this, offlineReady] {
        return offlineReady() && !processor->isParameterEnabled(P::offlineMonitorParameterId);
    };
    const auto toggleChoices = juce::StringArray { "OFF", "ON" };
    // Pressed in and filled while the window is open.
    // Its face names the action, OPEN when the window is closed and CLOSE when it is open.
    windowButton = addLocalChoice(mainRow, "WINDOW", { "OPEN", "CLOSE" }, [this](int index) {
        const bool open = index != 0;
        setAnalyzerRequestedOpen(open);
        syncAnalyzerWindow(open);
        refreshWindowControls();
    });
    windowButton->setToggleAppearance(true);
    windowButton->getProperties().set("toggleOffText", "OPEN");
    windowButton->getProperties().set("toggleOnText", "CLOSE");
    windowButton->getProperties().set("controlHelp", "Opens or closes the separate analyzer window");
    snapshotsButton = addAction(mainRow, "SNAPS", [this] { showSnapshots(); });
    snapshotsButton->getProperties().set("pageCornerArrow", true);
    snapshotsButton->getProperties().set("controlHelp", "Shows the spectrum snapshots you saved");
    addParameter(mainRow, P::analysisModeParameterId, "MODE",
        [this] { return offline.isAvailable() || processor->isOfflineMode(); });
    addParameter(mainRow, P::displayChoiceParameterId, "DISPLAY");
    takeControl = addLocalChoice(mainRow, "TAKE", { "TAKE 1", "TAKE 2" },
        [this](int index) { processor->setSelectedOfflineTakeNumber(index + 1); }, trackTake);
    freezeControl = addLocalChoice(mainRow, "FREEZE", toggleChoices, [this](int index) { setFrozen(index != 0); }, realtime);
    takeControl->getProperties().set("controlHelp", "Chooses which of the two captured takes is shown");
    freezeControl->getProperties().set("controlHelp", "Stops the live picture so you can study it");
    freezeControl->setToggleAppearance(true);
    addParameter(mainRow, P::compensationParameterId, "COMP", realtime);
    auto* offlineMonitorField = addParameter(mainRow, P::offlineMonitorParameterId, "MONITOR", offlineReady);
    auto* keepField = addParameter(mainRow, P::offlineKeepSecondTakeParameterId, "KEEP2T", offlineReady);
    auto* refreshField = addAction(mainRow, "REFR", [this] { processor->forceOfflineRefresh(); }, offlineReady);
    refreshField->getProperties().set("controlHelp", "Analyses the audio again");
    topControl = addLocalChoice(mainRow, "ONTOP", toggleChoices, [this](int index) {
        processor->getParameters().state.setProperty("ana.settings.alwaysOnTop", index != 0, nullptr);
        if (window) window->setPinned(index != 0);
    });
    topControl->getProperties().set("controlHelp", "Keeps the analyzer window on top of other windows");
    topControl->setToggleAppearance(true);

    const auto makeButton = [this](AnaRowsControl& group, const char* id, const char* label,
        const char* help, std::function<void()> action, Predicate active = {}, Predicate enabled = {})
    {
        const auto mode = active ? InternalControlButton::Mode::toggle : InternalControlButton::Mode::action;
        auto button = std::make_unique<InternalControlButton>(label, mode);
        auto* ptr = button.get();
        ptr->getProperties().set("controlHelp", help);
        ptr->getProperties().set("fitInternalLabel", true);
        ptr->readActive = std::move(active);
        ptr->onClick = [this, trigger = std::move(action)] { trigger(); settingsChanged(); };
        if (id != nullptr)
        {
            ptr->getProperties().set("anaHostSlotTarget", ava::ana_host_slot_targets::make(
                size_t(session->screensetBand), session->screensetSlot, id));
            ptr->slotAssignment = [ptr, id] { return parameter_control_support::makeSlotAssignment(*ptr, id); };
        }
        group.addAndMakeVisible(*ptr);
        group.buttons.push_back(std::move(button));
        // An "ON/OFF" button is named after its state.
        const bool stateNamed = juce::String(label) == "ON/OFF";
        if (stateNamed) ptr->setButtonText(ptr->readActive() ? "ON" : "OFF");
        groupRefresh.push_back([this, ptr, id, stateNamed, isEnabled = std::move(enabled)] {
            if (stateNamed) ptr->setButtonText(ptr->readActive() ? "ON" : "OFF");
            ptr->setEnabled((!isEnabled || isEnabled())
                && (id == nullptr || processor->isControlParameterInteractionEnabled(id)));
            ptr->repaint();
        });
        return ptr;
    };

    const auto makeToggle = [this, &makeButton](AnaRowsControl& group, const char* id,
        const char* label, const char* help, Predicate enabled = {})
    {
        return makeButton(group, id, label, help,
            [this, id] { processor->setPlainParameter(id, processor->isParameterEnabled(id) ? 0.0f : 1.0f); },
            [this, id] { return processor->isParameterEnabled(id); }, std::move(enabled));
    };

    const auto addControlGroup = [this](Row row, const char* anchorId, const char* title,
                                         const char* help, Predicate visible) -> AnaRowsControl&
    {
        auto group = std::make_unique<AnaRowsControl>(title);
        auto& result = *group;
        group->getProperties().set("controlHelp", help);
        auto* anchor = addParameter(row, anchorId, title, {}, std::move(visible));
        groupedFields.push_back(anchor);
        groupAnchors.emplace_back(anchor, group.get());
        groupedControls.push_back(std::move(group));
        return result;
    };

    const auto addMenuToggle = [this](ParameterField* tile, const char* label, const char* help,
                                      Predicate active, std::function<void()> action, Predicate enabled)
    {
        auto button = std::make_shared<InternalControlButton>(label, InternalControlButton::Mode::toggle);
        button->getProperties().set("controlHelp", help);
        button->readActive = active;
        button->onClick = [this, trigger = std::move(action)] { trigger(); settingsChanged(); };
        tile->addMenuButton(*button);
        // The refresh list owns the button.
        groupRefresh.push_back([button, active, isEnabled = std::move(enabled)]
        {
            button->setEnabled(!isEnabled || isEnabled());
            button->setActive(active());
        });
        groupRefresh.back()();
    };
    addMenuToggle(offlineMonitorField, "KEEP2T", "Keeps the second captured take",
        [this] { return processor->isParameterEnabled(P::offlineKeepSecondTakeParameterId); },
        [this] { processor->setPlainParameter(P::offlineKeepSecondTakeParameterId,
                     processor->isParameterEnabled(P::offlineKeepSecondTakeParameterId) ? 0.0f : 1.0f); },
        offlineReady);
    addMenuToggle(windowButton, "ONTOP", "Keeps the analyzer window on top of other windows",
        [this] { return alwaysOnTop(); },
        [this] { topControl->setSelectedChoiceIndex(alwaysOnTop() ? 0 : 1, true); }, {});
    groupedFields.push_back(keepField);
    groupedFields.push_back(topControl);

    const auto addGraphViews = [&](Row row, bool map, int corrMode, Predicate visible = {})
    {
        const auto select = [&](const char* spec, const char* corr) {
            return ana::submodules::selectedId(row == corrRow ? corr : spec, map, corrMode);
        };
        const auto* verticalZoom = select(P::specVerticalZoomParameterId, P::corrVerticalZoomParameterId);
        auto& views = addControlGroup(row, verticalZoom, "VIEWS-V", "Vertical zoom bar and readouts", visible);
        const auto horizontal = [this, map] { return !map || processor->isOfflineMode(); };
        views.middle = {
            makeToggle(views, verticalZoom, "ZMV", "Vertical zoom bar"),
            makeToggle(views, select(P::specVerticalReadoutsParameterId, P::corrVerticalReadoutsParameterId),
                       "ROV", "Vertical axis readouts")
        };
        const auto* horizontalZoom = select(P::specHorizontalZoomParameterId, P::corrHorizontalZoomParameterId);
        auto& across = addControlGroup(row, horizontalZoom, "VIEWS-H", "Horizontal zoom bar and readouts", visible);
        across.middle = {
            makeToggle(across, horizontalZoom,
                       "ZMH", "Horizontal zoom bar", horizontal),
            makeToggle(across, select(P::specHorizontalReadoutsParameterId, P::corrHorizontalReadoutsParameterId),
                       "ROH", "Horizontal axis readouts", horizontal)
        };

        const auto* horizontalCursor = select(P::specCursorReadoutParameterId, P::corrCursorReadoutParameterId);
        auto& cursor = addControlGroup(row, horizontalCursor, "CURSOR",
                                       "Cursor", std::move(visible));
        cursor.middle = {
            makeToggle(cursor, horizontalCursor, "CH", "Cursor horizontal value"),
            makeToggle(cursor, select(P::specCursorVerticalReadoutParameterId, P::corrCursorVerticalReadoutParameterId),
                       "CV", "Cursor vertical value"),
            makeToggle(cursor, select(P::specCursorNotesParameterId, P::corrCursorNotesParameterId),
                       "CN", "Cursor musical note")
        };
        cursor.bottom = {
            makeToggle(cursor, select(P::specClearOnPlayParameterId, P::corrClearOnPlayParameterId),
                       "CLR", "Clear when playback starts", realtime),
            makeToggle(cursor, select(P::specResetClickParameterId, P::corrResetClickParameterId),
                       "RST", "Reset by clicking the graph", realtime)
        };
    };

    const auto embedValue = [this](juce::Component& group, ParameterField& field, bool showName = false)
    {
        field.embedValue(showName);
        group.addAndMakeVisible(field);
        groupedFields.push_back(&field);
    };

    const auto timeHints = [](ParameterField* timeMs, ParameterField* timeNote, ParameterField* timeBase)
    {
    timeBase->getProperties().set("controlHelp", "Time is set in milliseconds or as a note length");
    timeMs->getProperties().set("controlHelp", "How many milliseconds of audio the view spans");
    timeNote->getProperties().set("controlHelp", "How long a stretch the view spans, as a note length");
    };

    // TIME is one tile, in milliseconds or in notes.
    const auto shareTile = [](ParameterField& milliseconds, ParameterField& notes, const char* id)
    {
        for (auto* field : {&milliseconds, &notes})
        {
            field->setComponentID(id);
            field->getProperties().set("dockIdentity", id);
        }
    };

    for (bool map : {false, true})
    {
        const auto row = map ? mapRow : freqRow;
        const auto add = [&](const char* id, const char* title, Predicate enabled = {}, Predicate visible = {}) {
            return addParameter(row, ana::submodules::selectedId(id, map, 0), title, std::move(enabled), std::move(visible));
        };
        add(P::specMonitorModeParameterId, "MONITOR");
        if (map)
        {
            add(P::specMapLeftToRightParameterId, "L-TO-R", realtime);
            add(P::specFrequencyScaleParameterId, "SCALE");
            add(P::specSlopeParameterId, "SLOPE");
            auto* mapMs = add(P::specMapTimeParameterId, "TIME", realtime, [this] { return !processor->isSpecMapTimeNoteBased(); });
            auto* mapNote = add(P::specMapNoteLengthParameterId, "TIME", realtime, [this] { return processor->isSpecMapTimeNoteBased(); });
            auto* mapBase = add(P::specMapTimeBaseParameterId, "TIMEBAS", realtime);
            timeHints(mapMs, mapNote, mapBase);
            mapBase->getProperties().set("valueDisplayPrefix", "TIMEBAS ");
            groupedFields.push_back(mapBase);
            mapMs->addMenuValue(*mapBase);
            mapNote->addMenuValue(*mapBase);
            shareTile(*mapMs, *mapNote, "ana-tile-map-time");
            add(P::specMapColourMapParameterId, "PALETTE");
            add(P::specMapHighQualityRenderingParameterId, "HQR");
            add(P::specFftSizeParameterId, "FFT-SZ");
            add(P::specMapTimeOverlapParameterId, "TM-OVR");
            add(P::specRangeHighParameterId, "AMP-HI");
            add(P::specRangeLowParameterId, "AMP-LO");
        }
        else
        {
            add(P::specSplitViewParameterId, "SPLIT", [this] {
                auto* mode = processor->getParameters().getRawParameterValue(P::specMonitorModeParameterId);
                const auto value = mode ? static_cast<ana::spec::MonitorMode>(juce::roundToInt(mode->load())) : ana::spec::MonitorMode::stereo;
                return value == ana::spec::MonitorMode::leftRight || value == ana::spec::MonitorMode::midSide;
            });
            add(P::specFrequencyScaleParameterId, "SCALE");
            add(P::specFftSizeParameterId, "FFT-SZ");
            add(P::specFftOverlapParameterId, "FFT-OVR");
            add(P::specAverageTimeParameterId, "AVG-TM", realtime);
            add(P::specSmoothingParameterId, "SMOOTH");
            add(P::specSlopeParameterId, "SLOPE");
            auto& style = addControlGroup(row, P::specFilledDisplayParameterId, "STYLE", "Graph fill and anti-aliasing", {});
            style.middle = {makeToggle(style, P::specFilledDisplayParameterId, "FILLED", "Fills the area under the graph line")};
            style.bottom = {makeToggle(style, P::specAntiAliasParameterId, "ALIAS", "Draws smoother graph lines")};
            auto& graph1 = addControlGroup(row, P::specFirstGraphParameterId, "GRAPH-1", "First graph: on or off, type and colour", {});
            graph1.middle = {makeToggle(graph1, P::specFirstGraphParameterId, "ON/OFF", "First graph on or off")};
            auto& graph2 = addControlGroup(row, P::specSecondGraphParameterId, "GRAPH-2", "Second graph: on or off, type and colour", {});
            auto* opacity = add(P::specGraphOpacityParameterId, "OPACITY");
            opacity->getProperties().set("valueDisplayPrefix", "OPACITY ");
            groupedFields.push_back(opacity);
            style.bottom.push_back(opacity);
            graph2.middle = {makeToggle(graph2, P::specSecondGraphParameterId, "ON/OFF", "Second graph on or off", realtime)};
            auto* first = add(P::specFirstGraphTypeParameterId, "1ST-TYP");
            firstGraphControl = dynamic_cast<ChoiceControl*>(first);
            auto* firstColour = add(P::specFirstGraphColourParameterId, "1ST-COL");
            auto* second = add(P::specSecondGraphTypeParameterId, "2ND-TYP", realtime);
            auto* secondColour = add(P::specSecondGraphColourParameterId, "2ND-COL", realtime);
            for (auto* value : {first, firstColour, second, secondColour}) groupedFields.push_back(value);
            graph1.bottom = {first, firstColour};
            graph2.bottom = {second, secondColour,
                             makeToggle(graph2, P::specFirstGraphAofParameterId, "AOF", "Average in offline mode")};
            graph2.getProperties().set("menuButtonsBesideFirst", true); // TYP AOF, then COL
        }
        addGraphViews(row, map, 0);
    }

    addParameter(corrRow, P::corrModeParameterId, "MODE");
    for (int mode = 0; mode < 3; ++mode)
    {
        const auto visible = [this, mode] { return processor->getCorrModeIndex() == mode; };
        const auto add = [&](const char* id, const char* title, Predicate enabled = {}) {
            return addParameter(corrRow, ana::submodules::selectedId(id, false, mode), title, std::move(enabled), visible);
        };
        add(P::corrFrequencyScaleParameterId, "SCALE");
        add(P::corrFftSizeParameterId, "FFT-SZ");
        add(P::corrFftOverlapParameterId, "FFT-OVR");
        add(P::corrAverageTimeParameterId, "AVG-TM", realtime);
        add(P::corrSmoothingParameterId, "SMOOTH");
        const auto* filled = ana::submodules::selectedId(P::corrFilledDisplayParameterId, false, mode);
        const auto* alias = ana::submodules::selectedId(P::corrAntiAliasParameterId, false, mode);
        auto& style = addControlGroup(corrRow, filled, "STYLE", "Graph fill and anti-aliasing", visible);
        style.middle = {makeToggle(style, filled, "FILLED", "Fills the area under the graph line")};
        style.bottom = {makeToggle(style, alias, "ALIAS", "Draws smoother graph lines")};
        auto* graph1 = addParameter(corrRow, ana::submodules::selectedId(P::corrFirstGraphParameterId, false, mode), "GRAPH-1", {}, visible);
        auto* graph2 = add(P::corrSecondGraphParameterId, "GRAPH-2", realtime);
        auto* opacity = add(P::corrGraphOpacityParameterId, "OPACITY");
        opacity->getProperties().set("valueDisplayPrefix", "OPACITY ");
        groupedFields.push_back(opacity);
        style.bottom.push_back(opacity);
        const auto intoMenu = [this](ParameterField* tile, ParameterField* value)
        {
            groupedFields.push_back(value);
            tile->addMenuValue(*value);
        };
        intoMenu(graph1, add(P::corrFirstGraphTypeParameterId, "1ST-TYP", realtime));
        intoMenu(graph1, add(P::corrFirstGraphColourParameterId, "1ST-COL"));
        intoMenu(graph2, add(P::corrSecondGraphTypeParameterId, "2ND-TYP", realtime));
        intoMenu(graph2, add(P::corrSecondGraphColourParameterId, "2ND-COL", realtime));
        addGraphViews(corrRow, false, mode, visible);
    }

    addParameter(lvlsRow, P::lvlsRmsWindowMsParameterId, "RMS-WIN", realtime);
    addParameter(lvlsRow, P::lvlsPeakHoldMsParameterId, "PK-HOLD", realtime);

    addParameter(lvlsRow, P::lvlsPeakRangeHighParameterId, "PEAK-HI");
    addParameter(lvlsRow, P::lvlsPeakRangeLowParameterId, "PEAK-LO");

    addParameter(lvlsRow, P::lvlsLoudnessRangeHighParameterId, "LUFS-HI");
    addParameter(lvlsRow, P::lvlsLoudnessRangeLowParameterId, "LUFS-LO");

    auto cursor = std::make_unique<AnaRowsControl>("CURSOR");
    cursor->getProperties().set("controlHelp", "Readout time and reset");
    auto* interval = addParameter(lvlsRow, P::lvlsReadoutIntervalMsParameterId, "RO-TIME", realtime);
    embedValue(*cursor, *interval);
    cursor->middle = {interval};
    cursor->bottom = {
        makeToggle(*cursor, P::lvlsClearOnPlayParameterId, "CLR", "Clears the meters each time playback starts", realtime),
        makeToggle(*cursor, P::lvlsResetClickParameterId, "RST", "Lets you reset a meter by clicking it", realtime)
    };
    groupAnchors.emplace_back(interval, cursor.get());
    groupedControls.push_back(std::move(cursor));

    auto& levelViews = addControlGroup(lvlsRow, P::lvlsPeakRmsVisibleParameterId, "VIEWS",
                                        "Visible meter groups", {});
    levelViews.middle = {
        makeToggle(levelViews, P::lvlsPeakRmsVisibleParameterId, "PKR", "Peak and RMS meters"),
        makeToggle(levelViews, P::lvlsLoudnessVisibleParameterId, "LDN", "Loudness meters")
    };
    levelViews.bottom = {
        makeToggle(levelViews, P::lvlsMetricsVisibleParameterId, "OTHERS", "Other readings")
    };

    auto* timeMs = addParameter(scopRow, P::scopTimeParameterId, "TIME", realtime, [this] { return !processor->isScopTimeNoteBased(); });
    auto* timeNote = addParameter(scopRow, P::scopNoteLengthParameterId, "TIME", realtime, [this] { return processor->isScopTimeNoteBased(); });
    auto* timeBase = addParameter(scopRow, P::scopTimeBaseParameterId, "TIMEBAS", realtime);
    timeHints(timeMs, timeNote, timeBase);
    timeBase->getProperties().set("valueDisplayPrefix", "TIMEBAS ");
    groupedFields.push_back(timeBase);
    timeMs->addMenuValue(*timeBase);
    timeNote->addMenuValue(*timeBase);
    shareTile(*timeMs, *timeNote, "ana-tile-scop-time");
    auto* slope = addParameter(scopRow, P::scopSlopeParameterId, "SLOPE", {}, {}, [this] {
        if (window) window->content.scop.refreshWaveform();
    });
    slope->getProperties().set("controlHelp", "Waveform slope tilt");
    const auto setLinkedNormalization = [this](bool enabled) {
        if (window) window->content.scop.setLinkedNormalization(enabled);
        else
        {
            processor->setScopLinkedNormalized(enabled);
            for (size_t band = 0; band < P::scopNormalizeParameterIds.size(); ++band)
            {
                if (enabled) processor->setScopBandNormalized(band, false);
                else processor->setScopNormalizedZoomDecibels(band, 0.0f);
            }
        }
    };
    normControl = addLocalChoice(scopRow, "NORM-AL", toggleChoices,
        [setLinkedNormalization](int index) { setLinkedNormalization(index != 0); });
    normControl->setToggleAppearance(true);
    normControl->setComponentID("ana-norm-all");
    auto actions = std::make_unique<AnaRowsControl>("ACTIONS");
    actions->getProperties().set("controlHelp", "Waveform actions");
    actions->middle = {
        makeButton(*actions, P::scopLinkedNormalizeParameterId, "NRM", "Normalize all bands together",
            [this, setLinkedNormalization] { setLinkedNormalization(!processor->isScopLinkedNormalized()); },
            [this] { return processor->isScopLinkedNormalized(); }),
        makeButton(*actions, nullptr, "CLR", "Clear the waveform",
            [this] { processor->requestScopClear(); }, {}, realtime)
    };
    groupedFields.push_back(normControl);
    groupAnchors.emplace_back(normControl, actions.get());
    groupedControls.push_back(std::move(actions));
    auto& fullView = addControlGroup(scopRow, P::scopOverallFullParameterId, "FULL-V", "Full view of the waveform", {});
    fullView.middle = {
        makeButton(fullView, P::scopOverallFullParameterId, "ON/OFF", "Full source view",
            [this] { processor->setScopFullSourceView(!processor->isScopFullSourceView()); },
            [this] { return processor->isScopFullSourceView(); })
    };
    addParameter(scopRow, P::scopOverallMonitorParameterId, "MONITOR",
        [this] { return processor->isScopFullSourceView(); });

    auto* crossovers = addParameter(scopRow, P::crossoverCountParameterId, "XOVERS", {}, {}, [this] {
        if (window) window->content.scop.refreshBandLayout();
        resized();
    });
    crossovers->getProperties().set("controlHelp", "Crossover split point count");
    for (size_t i = 0; i < P::crossoverParameterIds.size(); ++i)
        addParameter(scopRow, P::crossoverParameterIds[i], "SPLIT-" + juce::String(int(i + 1)),
            [this, i] { return i < processor->getCrossoverCount(); });
    auto style = std::make_unique<AnaRowsControl>("STYLE");
    style->getProperties().set("controlHelp", "How the waveform is drawn: layout, style and transparency");
    const auto filled = [this] {
        return !processor->isParameterEnabled(P::scopStyleParameterId);
    };
    style->middle = {
        makeButton(*style, P::scopEqualHeightParameterId, "EH", "Gives waveform bands equal heights.", [this] {
            processor->setPlainParameter(P::scopEqualHeightParameterId,
                processor->isParameterEnabled(P::scopEqualHeightParameterId) ? 0.0f : 1.0f);
            if (window) window->content.scop.refreshBandLayout();
        }, [this] { return processor->isParameterEnabled(P::scopEqualHeightParameterId); }),
        makeToggle(*style, P::scopLeftToRightParameterId, "LR", "Draws new audio from the left side towards the right", realtime),
        makeButton(*style, P::scopStyleParameterId, "ST", "Switches filled waveform or outline",
            [this, filled] { processor->setPlainParameter(P::scopStyleParameterId, filled() ? 1.0f : 0.0f); },
            filled)
    };
    auto* opacity = addParameter(scopRow, P::scopOpacityParameterId, "OPACITY");
    opacity->getProperties().set("controlHelp", "How solid or see-through the waveform is");
    opacity->getProperties().set("valueDisplayPrefix", "OPACITY ");
    groupedFields.push_back(opacity);
    style->bottom = {opacity};
    auto* styleAnchor = addParameter(scopRow, P::scopEqualHeightParameterId, "STYLE");
    groupedFields.push_back(styleAnchor);
    groupAnchors.emplace_back(styleAnchor, style.get());
    groupedControls.push_back(std::move(style));

    auto& scopeViews = addControlGroup(scopRow, P::scopToolsParameterId, "VIEWS-V",
                                       "Vertical zoom bar, readouts and tools", {});
    scopeViews.middle = {
        makeToggle(scopeViews, P::scopVerticalZoomControlsParameterId, "ZV", "Vertical zoom bar"),
        makeToggle(scopeViews, P::scopVerticalReadoutsParameterId, "RV", "Vertical axis readouts"),
        makeToggle(scopeViews, P::scopToolsParameterId, "TZ", "Shows or hides the waveform tools")
    };
    auto& scopeAcross = addControlGroup(scopRow, P::scopHorizontalZoomControlsParameterId, "VIEWS-H",
                                        "Horizontal zoom bar, readouts and band buttons", {});
    scopeAcross.middle = {
        makeToggle(scopeAcross, P::scopHorizontalZoomControlsParameterId, "ZH", "Shows or hides the horizontal zoom bar", offlineReady),
        makeToggle(scopeAcross, P::scopHorizontalReadoutsParameterId, "RH", "Shows or hides the values along the horizontal axis", offlineReady),
        makeToggle(scopeAcross, P::scopMonitorControlsParameterId, "BM", "Shows or hides the buttons for listening to single bands")
    };

    auto saver = std::make_unique<AnaRowsControl>("SAVER");
    saver->getProperties().set("controlHelp", "Settings for when the screensaver starts");
    auto* saverEnabled = addParameter(animRow, animation::screensaverId, "SAVER");
    saverEnabled->getProperties().set("controlHelp", "Turns the screensaver on or off");
    embedValue(*saver, *saverEnabled);
    saver->middle = {saverEnabled};
    saver->bottom = {makeToggle(*saver, "animation-play-on-pause", "ONPAUSE",
                                 "Starts the screensaver when playback is paused")};
    groupAnchors.emplace_back(saverEnabled, saver.get());
    groupedControls.push_back(std::move(saver));

    struct AnimationValue
    {
        juce::String id;
        const char* title;
        const char* help;
    };
    const auto groupAnimation = [&](const AnimationValue& first, const AnimationValue& second)
    {
        for (const auto* spec : {&first, &second})
            addParameter(animRow, spec->id.toRawUTF8(), spec->title)->getProperties().set("controlHelp", spec->help);
    };

    using animation::burningFilmProperty;
    groupAnimation({burningFilmProperty("speed"), "SPEED", "Sets the animation speed."},
        {"animation-pause-delay", "DELAY", "Sets screensaver start delay in ms"});
    groupAnimation({burningFilmProperty("color"), "COLOR", "Sets the animation color."},
        {burningFilmProperty("glow"), "GLOW", "Sets the glow intensity."});
    groupAnimation({burningFilmProperty("scale-factor"), "SCALE", "Sets the scale of the animation."},
        {burningFilmProperty("crop-y"), "CROP-Y", "Sets the vertical crop of the animation."});

}

LocalContinuousControl* View::configure(juce::String name, const ModuleActions& actions)
{
    caption = std::move(name);
    session->caption = caption;
    rows[mainRow]->setScrollLabel(caption);
    rows[mainRow]->setModuleActions(actions);
    if (window) window->setName(caption);
    return rows[mainRow]->getScrollControl();
}

std::vector<juce::Component*> View::rowControls(size_t row, std::vector<int>& spans) const
{
    std::vector<juce::Component*> controls;
    for (const auto& setting : fields[row])
    {
        auto* field = setting.field.get();
        const auto anchor = std::find_if(groupAnchors.begin(), groupAnchors.end(),
            [field](const auto& item) { return item.first == field; });
        if (setting.visible && !setting.visible()) continue;
        if (anchor != groupAnchors.end()) { controls.push_back(anchor->second); spans.push_back(1); }
        else if (std::find(groupedFields.begin(), groupedFields.end(), field) == groupedFields.end())
        {
            controls.push_back(field);
            spans.push_back(field->getLayoutCellSpan());
        }
    }
    return controls;
}

int View::preferredHeight(int) const
{
    return int(rows.size()) * (tileHeightForRows(2) + getUiGap(*this)) - getUiGap(*this);
}

const std::vector<juce::Component*>& View::showOnlyTile(const juce::String& id)
{
    soloTiles.clear();
    if (snapshot_ui::SnapshotsPanel::ownsTile(id))
    {
        ensureAnalyzer();
        if (window == nullptr) return soloTiles;
        snapshotsPanel = std::make_unique<snapshot_ui::SnapshotsPanel>(window->content.spec);
        if (snapshotsPanel->showOnlyTile(id) == nullptr) return soloTiles;
        soloTiles.push_back(snapshotsPanel.get());
    }
    for (const auto& group : groupedControls)
        if (group->getComponentID() == id) soloTiles.push_back(group.get());
    for (const auto& row : fields)
        for (const auto& setting : row)
            if (setting.field->getComponentID() == id) soloTiles.push_back(setting.field.get());
    for (auto* tile : soloTiles) addAndMakeVisible(*tile);
    resized();
    return soloTiles;
}

void View::layoutSoloTile()
{
    for (auto* tile : soloTiles)
    {
        tile->setBounds(getLocalBounds());
        for (const auto& row : fields)
            for (const auto& setting : row)
                if (setting.field.get() == tile && soloTiles.size() > 1 && setting.visible)
                    tile->setVisible(setting.visible());
    }
}

bool WindowSession::hasTile(const juce::String& id)
{
    if (!snapshot_ui::SnapshotsPanel::ownsTile(id)) return true;
    ensureAnalyzer();
    return window != nullptr && snapshot_ui::SnapshotsPanel::tileExists(window->content.spec, id);
}

void View::resized()
{
    if (!soloTiles.empty())
    {
        layoutSoloTile();
        laidOutCorrMode = processor->getCorrModeIndex();
        laidOutMapNote = processor->isSpecMapTimeNoteBased();
        laidOutScopNote = processor->isScopTimeNoteBased();
        laidOutCrossovers = processor->getCrossoverCount();
        return;
    }
    for (size_t i = 0; i < rows.size(); ++i)
    {
        std::vector<int> spans;
        const auto controls = rowControls(i, spans);
        auto& row = i == mainRow ? *topRow : *rows[i];
        const auto line = tileHeightForRows(2);
        row.layoutInline({0, int(i) * (line + getUiGap(*this)), getWidth(), line}, controls, true, spans);
    }
    const auto height = preferredHeight(getWidth());
    if (isShowing() && getHeight() != height)
        if (auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>())
            juce::MessageManager::callAsync([safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(editor)]
                { if (safe != nullptr) safe->resized(); });
    laidOutCorrMode = processor->getCorrModeIndex();
    laidOutMapNote = processor->isSpecMapTimeNoteBased();
    laidOutScopNote = processor->isScopTimeNoteBased();
    laidOutCrossovers = processor->getCrossoverCount();
}

bool View::alwaysOnTop() const { return session->alwaysOnTop(); }

bool WindowSession::alwaysOnTop() const
{
    return bool(processor->getParameters().state.getProperty("ana.settings.alwaysOnTop", false));
}

// REAPER SDK screenset_registerNew ABI. Register the actual module identity,
// not the current track number, caption, native pointer or FX chain index.
void WindowSession::registerScreenset()
{
    if (!screensetId.empty()) return;
    using Register = void (*)(char*, decltype(&WindowSession::screensetCallback), void*);
    const auto reg = reinterpret_cast<Register>(hostContext.getReaperApi("screenset_registerNew"));
    const auto unreg = reinterpret_cast<ScreensetUnregister>(hostContext.getReaperApi("screenset_unregister"));
    if (!reg || !unreg) return; // other hosts / unavailable REAPER extension
    const auto location = hostContext.getFxLocation();
    if (location.fxGuid.isEmpty()) return;
    screensetId = ("AVA_ANA_" + location.fxGuid + "_" + juce::String(screensetInstance)
        + "_" + juce::String(screensetBand)
        + "_" + juce::String(screensetSlot)).toStdString();
    screensetUnregister = unreg;
    const juce::ScopedValueSetter<bool> guard(registeringScreenset, true);
    reg(screensetId.data(), &WindowSession::screensetCallback, this);
}
void WindowSession::unregisterScreenset()
{
    if (screensetUnregister && !screensetId.empty()) screensetUnregister(screensetId.data());
    screensetUnregister = nullptr;
    screensetId.clear();
}
std::intptr_t WindowSession::screensetCallback(int action, const char*, void* user, void* data, int length)
{
    if (auto* view = static_cast<WindowSession*>(user)) return view->handleScreenset(action, data, length);
    return 0;
}
std::intptr_t WindowSession::handleScreenset(int action, void* data, int length)
{
    using namespace window_screenset;
    if (retired) return 0;
    switch (action)
    {
        case getHwnd:
            return window && window->isVisible() && window->getPeer() != nullptr
                ? reinterpret_cast<std::intptr_t>(window->getWindowHandle()) : 0;
        case isDocked:
        case switchDock: return 0; // ANA is a floating window, not a REAPER docker.
        case wantStateSize: return bytes;
        case saveState:
        {
            // Read the actual current frame at SAVE, not a cached last resize.
            const auto placement = window && window->isShowing() && window->getPeer() != nullptr
                ? window->currentPlacement() : savedPlacement(*processor);
            const auto p = placement.position.value_or(Position{});
            return encode({p.x, p.y, placement.size.x, placement.size.y,
                isAnalyzerRequestedOpen(), placement.position.has_value()}, data, length);
        }
        case loadState:
        {
            // Registration during project load can replay the previous/global
            // screenset. The saved project WIND state is authoritative then.
            // A missing record is not an explicit close request.
            if (!shouldApplyLoad(registeringScreenset, data, length)) return 0;
            const auto loaded = decode(data, length);
            if (!loaded) return 0;
            auto placement = savedPlacement(*processor);
            placement.size = boundedSize({loaded->width, loaded->height});
            if (loaded->positioned) placement.position = Position{loaded->x, loaded->y};
            storePlacement(*processor, placement);
            // The incoming geometry must win over any pending mouse gesture.
            if (window) window->restoreGeometryFromState();
            setAnalyzerRequestedOpen(loaded->open);
            syncAnalyzerWindow();
            return 0;
        }
        default: return 0;
    }
}

void WindowSession::ensureAnalyzer()
{
    if (!retired && !window)
    {
        window = std::make_unique<AnalyzerWindow>(*processor, [this] {
            if (auto* root = owner.getComponent()) root->toFront(true);
        }, [this](const juce::String& id) { return !retired && assignSlot ? assignSlot(id) : ava::HostSlotAssignmentResult::unchanged; });
        window->setName(caption);
        window->setHostFocusTarget([this]() -> void* {
            if (auto getMain = reinterpret_cast<void* (*)()>(hostContext.getReaperApi("GetMainHwnd"))) return getMain();
            return nullptr;
        });
    }
}

bool WindowSession::isAnalyzerRequestedOpen() const
{
    return bool(processor->getParameters().state.getProperty(Processor::editorWindowOpenStateKey, false));
}

void WindowSession::setAnalyzerRequestedOpen(bool open)
{
    // Only an explicit WIND action changes the saved preference. The View
    // may be destroyed or hidden by the host without closing WIND logically.
    if (!retired && isAnalyzerRequestedOpen() != open)
        processor->getParameters().state.setProperty(Processor::editorWindowOpenStateKey, open, nullptr);
}

void WindowSession::setOwner(juce::Component* root)
{
    if (retired) return;
    if (root != nullptr && root->getPeer() != nullptr && root->isShowing()) owner = root;
}

void WindowSession::syncAnalyzerWindow(bool raise)
{
    if (retired) return;
    auto* root = owner.getComponent();
    if (root != nullptr && (root->getPeer() == nullptr || !root->isShowing())) root = nullptr;
    if (isAnalyzerRequestedOpen() && (root != nullptr || !screensetId.empty()))
    {
        // Project load may never create an AudioProcessorEditor. The native
        // ANA peer is independent and can open with no AVA owner attached.
        if (!window || !window->isVisible())
        {
            ensureAnalyzer();
            window->showWindow(root, alwaysOnTop(), raise);
            window->content.sync();
        }
        else window->setOwner(root);
    }
    else if (window && window->isVisible()) window->closeButtonPressed();
}

void View::ensureAnalyzer() { session->ensureAnalyzer(); }
void View::setAnalyzerRequestedOpen(bool open) { session->setAnalyzerRequestedOpen(open); }
void View::syncAnalyzerWindow(bool raise)
{
    auto* root = getTopLevelComponent();
    if (root != this) session->setOwner(root);
    session->syncAnalyzerWindow(raise);
}

void View::refreshWindowControls()
{
    const int shown = window && window->isVisible() ? 1 : 0;
    if (windowButton != nullptr && windowButton->getSelectedChoiceIndex() != shown)
        windowButton->setSelectedChoiceIndex(shown, false);
}

void View::refreshAnalyzer()
{
    if (window) window->content.sync();
}

void View::settingsChanged()
{
    refreshAnalyzer();
    if (window) window->content.refreshSettings();
    if (laidOutCorrMode != processor->getCorrModeIndex()
        || laidOutMapNote != processor->isSpecMapTimeNoteBased()
        || laidOutScopNote != processor->isScopTimeNoteBased()
        || laidOutCrossovers != processor->getCrossoverCount())
        resized();
}

bool View::isFrozen() const
{
    switch (processor->getAnalyzerPageState()) {
        case ana::AnalyzerPage::spec: return processor->getSpecProcessor().isFrozen();
        case ana::AnalyzerPage::corr: return processor->getCorrProcessor().isFrozen();
        case ana::AnalyzerPage::lvls: return processor->getLvlsProcessor().isFrozen();
        case ana::AnalyzerPage::scop: return window && window->content.scop.isFrozen();
    }
    return false;
}

void View::setFrozen(bool freeze)
{
    if (processor->isOfflineMode()) return;
    switch (processor->getAnalyzerPageState()) {
        case ana::AnalyzerPage::spec: processor->getSpecProcessor().setFrozen(freeze); break;
        case ana::AnalyzerPage::corr: processor->getCorrProcessor().setFrozen(freeze); break;
        case ana::AnalyzerPage::lvls: processor->getLvlsProcessor().setFrozen(freeze); break;
        case ana::AnalyzerPage::scop: if (window) window->content.scop.setFrozen(freeze); break;
    }
}

void View::refreshControls()
{
    for (auto& row : fields)
        for (auto& setting : row)
        {
            const bool enabled = !setting.enabled || setting.enabled();
            if (auto* numeric = dynamic_cast<ParameterControl*>(setting.field.get()))
            {
                const auto allowed = enabled && processor->isControlParameterInteractionEnabled(numeric->getParameterId());
                if (numeric->isInteractionEnabled() != allowed) numeric->setInteractionEnabled(allowed);
            }
            else if (auto* boundChoice = dynamic_cast<ChoiceControl*>(setting.field.get()))
            {
                const auto allowed = enabled && processor->isControlParameterInteractionEnabled(boundChoice->getParameterId());
                if (boundChoice->isInteractionEnabled() != allowed) boundChoice->setInteractionEnabled(allowed);
            }
            else if (auto* choice = dynamic_cast<ChoiceField*>(setting.field.get()))
            {
                if (choice->isInteractionEnabled() != enabled) choice->setInteractionEnabled(enabled);
            }
        }
    for (auto& refresh : groupRefresh) refresh();
    takeControl->setSelectedChoiceIndex(processor->getSelectedOfflineTakeNumber() - 1, false);
    freezeControl->setSelectedChoiceIndex(isFrozen() ? 1 : 0, false);
    topControl->setSelectedChoiceIndex(alwaysOnTop() ? 1 : 0, false);
    normControl->setSelectedChoiceIndex(processor->isScopLinkedNormalized() ? 1 : 0, false);
    refreshWindowControls();
    const bool forced = processor->isOfflineMode() && processor->isParameterEnabled(Processor::specFirstGraphAofParameterId);
    if (firstGraphControl != nullptr && forced != aofForced)
    {
        aofForced = forced;
        firstGraphControl->setChoiceEnabled(1, !forced);
        if (forced) firstGraphControl->setOverrideText("AVG");
        else firstGraphControl->clearOverrideText();
    }
}

void View::timerCallback()
{
    if (session->isRetired()) return;
    if (snapshotsPanel && snapshotsPanel->isShowing()) snapshotsPanel->refresh();
    syncAnalyzerWindow();
    refreshControls();
    if (laidOutCorrMode != processor->getCorrModeIndex()
        || laidOutMapNote != processor->isSpecMapTimeNoteBased()
        || laidOutScopNote != processor->isScopTimeNoteBased()
        || laidOutCrossovers != processor->getCrossoverCount()) resized();
}

void WindowSession::timerCallback()
{
    if (retired) return;
    if (screensetId.empty()) registerScreenset();
    syncAnalyzerWindow();
    auto* root = owner.getComponent();
    if (!isAnalyzerRequestedOpen() && (root == nullptr || !root->isShowing())) return;
    offline.update(*processor);
    if (window)
    {
        window->content.setProgress(offline.getProgress());
        if (window->isVisible())
        {
            window->setPinned(alwaysOnTop());
            int transport = processor->getHostTransportState();
            if (processor->isParameterEnabled("animation-play-on-pause"))
            {
                using GetPlayStateEx = int (*)(void*);
                if (auto getState = reinterpret_cast<GetPlayStateEx>(hostContext.getReaperApi("GetPlayStateEx")))
                {
                    const auto location = hostContext.getFxLocation();
                    if (location.project != 0)
                    {
                        const int state = getState(reinterpret_cast<void*>(location.project));
                        transport = (state & 2) != 0 ? 0 : ((state & 5) != 0 ? 1 : 0);
                    }
                }
            }
            window->content.setTransportState(transport);
        }
    }
}
void View::showSnapshots()
{
    auto* editor = findParentComponentOfClass<AvaAudioProcessorEditor>();
    if (editor == nullptr) return;
    ensureAnalyzer(); // Shared spectrum model; does not show WIND.
    if (!window) return;
    if (!snapshotsPanel)
    {
        snapshotsPanel = std::make_unique<snapshot_ui::SnapshotsPanel>(window->content.spec);
        // The page is not inside the module, so its tiles carry the module's identity for DOCK.
        auto& page = snapshotsPanel->getProperties();
        page.set("anaDockControl", true);
        page.set("moduleSlotUid", session->screensetSlot);
        page.set("moduleSlotBand", session->screensetBand);
        page.set("dockInstance", session->screensetInstance);
    }
    editor->openAnaSnapshotsPage(*snapshotsPanel);
}
}
