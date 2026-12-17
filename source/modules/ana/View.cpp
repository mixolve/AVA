#include "View.h"
#include "../../shell/Editor.h"
#include "../../shell/AnaHostSlotTargets.h"
#include "../../shell/ParameterControl.h"
#include "../../shell/ChoiceControl.h"
#include "../../shell/UiFrameClock.h"
#include "../../shell/Style.h"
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
#include "SquareControl.h"
#include "ScopLayout.h"
#include "EditorMinimumWidth.h"
#include "NumericValueBox.h"
#include "AnimationOverlay.h"
#include "AnimationState.h"
#include "SnapshotsPanel.h"
#include <array>
namespace ava::modules::ana_module {
namespace {
// Layout taken from ANA/shell/EditorGeometry.cpp. Use the original graph views,
// control dimensions, background and reserved UD overlay, not a new graph renderer.
class AnalyzerContent final : public juce::Component {
public:
    AnalyzerContent(Processor& p, std::function<void()> showSettings)
        : spec(p), scop(p), corr(p), lvls(p), processor(p) {
        setName("editor"); getProperties().set("emptyEditorBackground",true);
        for (auto* c: views()) addChildComponent(*c);
        updateButton.setSlotIndicatorVisible(false); updateButton.setTextHorizontalInset(2);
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
        juce::ComponentBoundsConstrainer::checkBounds(bounds, previousBounds, limits, top, left, bottom, right);
        if (targets.empty() || !(top || left || bottom || right)) return;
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
    const auto minimum = boundedSize({0, 0});
    AnalyzerPlacement result {std::nullopt, boundedSize({
        int(state.getProperty(Processor::editorWidthStateKey, minimum.x)),
        int(state.getProperty(Processor::editorHeightStateKey, minimum.y))})};
    const auto parts = juce::StringArray::fromTokens(state.getProperty(Processor::editorBoundsStateKey).toString(), ",", "");
    if (parts.size() == 4)
    {
        const auto x = parseCoordinate(parts[0]), y = parseCoordinate(parts[1]);
        const auto w = parseCoordinate(parts[2]), h = parseCoordinate(parts[3]);
        if (x && y && w && h && *w > 0 && *h > 0)
            return {Position {*x, *y}, boundedSize({*w, *h})};
    }
    // V3–V5 project chunks kept position and dimensions separately.
    const auto pos = juce::StringArray::fromTokens(state.getProperty(Processor::editorPositionStateKey).toString(), ",", "");
    if (pos.size() == 2)
    {
        const auto x = parseCoordinate(pos[0]), y = parseCoordinate(pos[1]);
        if (x && y) result.position = Position {*x, *y};
    }
    if (!result.position && state.hasProperty(Processor::editorXStateKey) && state.hasProperty(Processor::editorYStateKey))
    {
        const auto x = parseCoordinate(state.getProperty(Processor::editorXStateKey).toString());
        const auto y = parseCoordinate(state.getProperty(Processor::editorYStateKey).toString());
        if (x && y) result.position = Position {*x, *y};
    }
    return result;
}
void storePlacement(Processor& processor, const AnalyzerPlacement& placement)
{
    if (!placement.position) return;
    const auto p = *placement.position;
    const auto size = boundedSize(placement.size);
    processor.getParameters().state.setProperty(Processor::editorBoundsStateKey,
        juce::String(p.x) + "," + juce::String(p.y) + "," + juce::String(size.x) + "," + juce::String(size.y), nullptr);
}
}

class AnalyzerWindow final : public BorderlessWindow {
public:
    AnalyzerWindow(Processor& p, std::function<void()> showSettings)
        : BorderlessWindow("ANA"), content(p, std::move(showSettings)), processor(p), observed(savedPlacement(p))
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

WindowSession::WindowSession(std::shared_ptr<Processor> p, const ava::host::TrackContext& host, int instance, int band, int slot)
    : screensetInstance(instance), screensetBand(band), screensetSlot(slot), processor(std::move(p)), hostContext(host), offline(host)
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
    const std::array<const char*, rowCount> names { "ANA", "FREQ", "MAP", "CORR", "LVLS", "SCOP", "ANIM" };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        rows[i] = std::make_unique<HeaderControlRow>(*this);
        rows[i]->attach("ana-" + juce::String(names[i]).toLowerCase());
        rows[i]->setScrollLabel(names[i]);
    }
    buildControls();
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
    auto* result = field.get();
    fields[row].push_back({std::move(field), std::move(visible), std::move(enabled)});
    return result;
}

PushControl* View::addAction(Row row, const juce::String& title, std::function<void()> action, Predicate enabled)
{
    auto field = std::make_unique<PushControl>(title, false);
    field->setName(title.toLowerCase());
    field->setComponentID("ana-" + title.toLowerCase().replaceCharacter(' ', '-'));
    field->setBottomIndicatorsVisible(false, false);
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
    field->setBottomIndicatorsVisible(false, false);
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
    windowButton = addAction(mainRow, "WIND", [this] {
        const bool open = !isAnalyzerRequestedOpen();
        setAnalyzerRequestedOpen(open);
        syncAnalyzerWindow(open);
        refreshWindowControls();
    });
    windowButton->getProperties().set("pushOpensWindow", true);
    snapshotsButton = addAction(mainRow, "SNAPS", [this] { showSnapshots(); });
    snapshotsButton->getProperties().set("pageCornerArrow", true);
    addParameter(mainRow, P::analysisModeParameterId, "MODE",
        [this] { return offline.isAvailable() || processor->isOfflineMode(); });
    addParameter(mainRow, P::displayChoiceParameterId, "DISPLAY");
    takeControl = addLocalChoice(mainRow, "TAKE", { "TAKE 1", "TAKE 2" },
        [this](int index) { processor->setSelectedOfflineTakeNumber(index + 1); }, trackTake);
    freezeControl = addLocalChoice(mainRow, "FREEZE", toggleChoices, [this](int index) { setFrozen(index != 0); }, realtime);
    freezeControl->setToggleAppearance(true);
    addParameter(mainRow, P::compensationParameterId, "COMP", realtime);
    addParameter(mainRow, P::offlineMonitorParameterId, "MONITOR", offlineReady);
    addParameter(mainRow, P::offlineKeepSecondTakeParameterId, "KST", offlineReady);
    addAction(mainRow, "REFR", [this] { processor->forceOfflineRefresh(); }, offlineReady);
    topControl = addLocalChoice(mainRow, "ON-TOP", toggleChoices, [this](int index) {
        processor->getParameters().state.setProperty("ana.settings.alwaysOnTop", index != 0, nullptr);
        if (window) window->setPinned(index != 0);
    });
    topControl->setToggleAppearance(true);

    for (bool map : {false, true})
    {
        const auto row = map ? mapRow : freqRow;
        const auto add = [&](const char* id, const char* title, Predicate enabled = {}, Predicate visible = {}) {
            return addParameter(row, ana::submodules::selectedId(id, map, 0), title, std::move(enabled), std::move(visible));
        };
        add(P::specMonitorModeParameterId, "MONITOR");
        if (map)
        {
            add(P::specMapTimeParameterId, "TIME", realtime, [this] { return !processor->isSpecMapTimeNoteBased(); });
            add(P::specMapNoteLengthParameterId, "TIME", realtime, [this] { return processor->isSpecMapTimeNoteBased(); });
            add(P::specMapTimeBaseParameterId, "TIMEBAS", realtime);
            add(P::specFrequencyScaleParameterId, "SCALE");
            add(P::specMapColourMapParameterId, "PALETTE");
            add(P::specFftSizeParameterId, "FFT-SZ");
            add(P::specMapTimeOverlapParameterId, "TM-OVR");
            add(P::specSlopeParameterId, "SLOPE");
            add(P::specRangeHighParameterId, "AMP-HI");
            add(P::specRangeLowParameterId, "AMP-LO");
            add(P::specMapHighQualityRenderingParameterId, "HQR");
            add(P::specMapLeftToRightParameterId, "L-TO-R", realtime);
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
            add(P::specFilledDisplayParameterId, "FILLED");
            add(P::specSecondGraphParameterId, "GRAPH-2", realtime);
            auto* first = add(P::specFirstGraphTypeParameterId, "1ST-TYP");
            firstGraphControl = dynamic_cast<ChoiceControl*>(first);
            if (first != nullptr)
                first->setBottomActions({{"AOF", [this] {
                    processor->setPlainParameter(P::specFirstGraphAofParameterId, processor->isParameterEnabled(P::specFirstGraphAofParameterId) ? 0.0f : 1.0f);
                    settingsChanged();
                }, [this] { return processor->isParameterEnabled(P::specFirstGraphAofParameterId); }}});
            add(P::specFirstGraphColourParameterId, "1ST-COL");
            add(P::specSecondGraphTypeParameterId, "2ND-TYP", realtime);
            add(P::specSecondGraphColourParameterId, "2ND-COL", realtime);
            add(P::specGraphOpacityParameterId, "OPACITY");
            add(P::specAntiAliasParameterId, "ALIAS");
        }
        add(P::specClearOnPlayParameterId, "CLR-PL", realtime);
        add(P::specResetClickParameterId, "RST-CL", realtime);
        add(P::specCursorReadoutParameterId, "CUR-H");
        add(P::specCursorVerticalReadoutParameterId, "CUR-V");
        const auto horiz = [this, map] { return !map || processor->isOfflineMode(); };
        add(P::specHorizontalZoomParameterId, "ZOOM-H", horiz);
        add(P::specVerticalZoomParameterId, "ZOOM-V");
        add(P::specHorizontalReadoutsParameterId, "RO-H", horiz);
        add(P::specVerticalReadoutsParameterId, "RO-V");
        add(P::specCursorNotesParameterId, "CUR-NT");
    }

    addParameter(corrRow, P::corrModeParameterId, "MODE");
    for (int mode = 0; mode < 3; ++mode)
    {
        const auto visible = [this, mode] { return processor->getCorrModeIndex() == mode; };
        const auto add = [&](const char* id, const char* title, Predicate enabled = {}) {
            addParameter(corrRow, ana::submodules::selectedId(id, false, mode), title, std::move(enabled), visible);
        };
        add(P::corrFrequencyScaleParameterId, "SCALE");
        add(P::corrFftSizeParameterId, "FFT-SZ");
        add(P::corrFftOverlapParameterId, "FFT-OVR");
        add(P::corrAverageTimeParameterId, "AVG-TM", realtime);
        add(P::corrSmoothingParameterId, "SMOOTH");
        add(P::corrFilledDisplayParameterId, "FILLED");
        add(P::corrSecondGraphParameterId, "GRAPH-2", realtime);
        add(P::corrFirstGraphTypeParameterId, "1ST-TYP", realtime);
        add(P::corrFirstGraphColourParameterId, "1ST-COL");
        add(P::corrSecondGraphTypeParameterId, "2ND-TYP", realtime);
        add(P::corrSecondGraphColourParameterId, "2ND-COL", realtime);
        add(P::corrGraphOpacityParameterId, "OPACITY");
        add(P::corrClearOnPlayParameterId, "CLR-PL", realtime);
        add(P::corrResetClickParameterId, "RST-CL", realtime);
        add(P::corrCursorReadoutParameterId, "CUR-H");
        add(P::corrCursorVerticalReadoutParameterId, "CUR-V");
        add(P::corrHorizontalZoomParameterId, "ZOOM-H");
        add(P::corrVerticalZoomParameterId, "ZOOM-V");
        add(P::corrHorizontalReadoutsParameterId, "RO-H");
        add(P::corrVerticalReadoutsParameterId, "RO-V");
        add(P::corrCursorNotesParameterId, "CUR-NT");
    }

    addParameter(lvlsRow, P::lvlsRmsWindowMsParameterId, "RMS-WIN", realtime);
    addParameter(lvlsRow, P::lvlsPeakHoldMsParameterId, "PK-HOLD", realtime);
    addParameter(lvlsRow, P::lvlsReadoutIntervalMsParameterId, "RO-TIME", realtime);
    addParameter(lvlsRow, P::lvlsPeakRangeHighParameterId, "PEAK-HI");
    addParameter(lvlsRow, P::lvlsPeakRangeLowParameterId, "PEAK-LO");
    addParameter(lvlsRow, P::lvlsLoudnessRangeHighParameterId, "LUFS-HI");
    addParameter(lvlsRow, P::lvlsLoudnessRangeLowParameterId, "LUFS-LO");
    addParameter(lvlsRow, P::lvlsClearOnPlayParameterId, "CLR-PL", realtime);
    addParameter(lvlsRow, P::lvlsResetClickParameterId, "RST-CL", realtime);
    for (const auto& item : std::array<std::pair<const char*, const char*>, 3> {{
        {P::lvlsPeakRmsVisibleParameterId, "PK/RMS"},
        {P::lvlsLoudnessVisibleParameterId, "LDNESS"},
        {P::lvlsMetricsVisibleParameterId, "OTHERS"} }})
    {
        const auto* id = item.first;
        addParameter(lvlsRow, id, item.second);
    }

    addParameter(scopRow, P::scopTimeParameterId, "TIME", realtime, [this] { return !processor->isScopTimeNoteBased(); });
    addParameter(scopRow, P::scopNoteLengthParameterId, "TIME", realtime, [this] { return processor->isScopTimeNoteBased(); });
    addParameter(scopRow, P::scopTimeBaseParameterId, "TIMEBAS", realtime);
    addParameter(scopRow, P::scopSlopeParameterId, "SLOPE", {}, {}, [this] { if (window) window->content.scop.refreshWaveform(); });
    normControl = addLocalChoice(scopRow, "NORM-AL", toggleChoices, [this](int index) {
        if (window) window->content.scop.setLinkedNormalization(index != 0);
        else
        {
            processor->setScopLinkedNormalized(index != 0);
            for (size_t band = 0; band < P::scopNormalizeParameterIds.size(); ++band)
            {
                if (index != 0) processor->setScopBandNormalized(band, false);
                else processor->setScopVerticalZoomDecibels(band, 0.0f);
            }
        }
    });
    normControl->setToggleAppearance(true);
    normControl->setComponentID("ana-norm-all"); // retain the saved DOCK identity
    if (auto* full = dynamic_cast<ParameterControl*>(addParameter(scopRow, P::scopOverallFullParameterId, "FULL")))
        full->setBinaryToggleAction([this]
        {
            processor->setScopFullSourceView(!processor->isScopFullSourceView());
            settingsChanged();
        });
    addAction(scopRow, "CLEAR", [this] { processor->requestScopClear(); }, realtime);
    addParameter(scopRow, P::scopOverallMonitorParameterId, "MONITOR", [this] { return processor->isScopFullSourceView(); });
    addParameter(scopRow, P::crossoverCountParameterId, "XOVERS", {}, {}, [this] {
        if (window) window->content.scop.refreshBandLayout();
    });
    for (size_t i = 0; i < P::crossoverParameterIds.size(); ++i)
        addParameter(scopRow, P::crossoverParameterIds[i], "SPLIT-" + juce::String(int(i + 1)),
            [this, i] { return i < processor->getCrossoverCount(); });
    addParameter(scopRow, P::scopEqualHeightParameterId, "EQUAL-H", {}, {}, [this] {
        if (window) window->content.scop.refreshBandLayout();
    });
    addParameter(scopRow, P::scopLeftToRightParameterId, "L-TO-R", realtime);
    addParameter(scopRow, P::scopStyleParameterId, "STYLE");
    addParameter(scopRow, P::scopOpacityParameterId, "OPACITY");
    const auto offlineMode = [this] { return processor->isOfflineMode(); };
    addParameter(scopRow, P::scopHorizontalZoomControlsParameterId, "ZOOM-H", offlineMode);
    addParameter(scopRow, P::scopVerticalZoomControlsParameterId, "ZOOM-V");
    addParameter(scopRow, P::scopHorizontalReadoutsParameterId, "RO-H", offlineMode);
    addParameter(scopRow, P::scopVerticalReadoutsParameterId, "RO-V");
    addParameter(scopRow, P::scopMonitorControlsParameterId, "BAND-MN");
    addParameter(scopRow, P::scopToolsParameterId, "TOOLS");

    for (const auto& definition : animation::animationParameterDefinitions())
        addParameter(animRow, definition.property.toRawUTF8(), definition.title);
}

void View::configure(juce::String name, std::function<bool()> readBP, std::function<void()> toggleBP,
                     std::function<void()> copy, std::function<void()> paste)
{
    caption = std::move(name);
    session->caption = caption;
    rows[mainRow]->setScrollLabel(caption);
    rows[mainRow]->setModuleActions(readBP, toggleBP, copy, paste);
    if (window) window->setName(caption);
}

int View::preferredHeight(int) const
{
    return int(rowCount) * getSquareControlSize(*this) + int(rowCount - 1) * getUiRowGap(*this);
}

void View::resized()
{
    const auto side = getSquareControlSize(*this);
    const auto step = side + getUiRowGap(*this);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        std::vector<juce::Component*> controls;
        for (auto& setting : fields[i])
            if (!setting.visible || setting.visible()) controls.push_back(setting.field.get());
        rows[i]->layoutModuleControls({0, int(i) * step, getWidth(), side}, controls);
    }
    laidOutCorrMode = processor->getCorrModeIndex();
    laidOutMapNote = processor->isSpecMapTimeNoteBased();
    laidOutScopNote = processor->isScopTimeNoteBased();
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
            if (placement.position) storePlacement(*processor, placement);
            else
            {
                auto& state = processor->getParameters().state;
                state.setProperty(Processor::editorWidthStateKey, placement.size.x, nullptr);
                state.setProperty(Processor::editorHeightStateKey, placement.size.y, nullptr);
            }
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
        });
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
bool View::isAnalyzerRequestedOpen() const { return session->isAnalyzerRequestedOpen(); }
void View::setAnalyzerRequestedOpen(bool open) { session->setAnalyzerRequestedOpen(open); }
void View::syncAnalyzerWindow(bool raise)
{
    auto* root = getTopLevelComponent();
    if (root != this) session->setOwner(root);
    session->syncAnalyzerWindow(raise);
}

void View::refreshWindowControls()
{
    const auto update = [](PushControl* button, bool visible) {
        if (button != nullptr && button->getRestingState() != visible)
            button->setRestingState(visible);
    };
    update(windowButton, window && window->isVisible());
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
        || laidOutScopNote != processor->isScopTimeNoteBased())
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
        || laidOutScopNote != processor->isScopTimeNoteBased()) resized();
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
        snapshotsPanel = std::make_unique<snapshot_ui::SnapshotsPanel>(window->content.spec,
            [safe = juce::Component::SafePointer<AvaAudioProcessorEditor>(editor)] {
                if (safe) safe->closeAnaSnapshotsPage();
            });
    editor->openAnaSnapshotsPage(*snapshotsPanel);
}
}
