#include "Editor.h"
#include "Processor.h"
#include "EditorStateSchema.h"
#include "WindowGeometry.h"
#include <optional>

namespace
{
// The host scales this outer editor for display DPI. Window height is selected
// from UNIT / WINDOW HEIGHT, not by dragging a host/window edge.
class ZoomedEditor final : public juce::AudioProcessorEditor,
                           public DockWindowResizer,
                           private juce::ValueTree::Listener,
                           private juce::AsyncUpdater
{
public:
    explicit ZoomedEditor(AvaAudioProcessor& processorToEdit)
        : AudioProcessorEditor(processorToEdit), state(processorToEdit.getValueTreeState().state), content(processorToEdit)
    {
        setName("zoomed-editor");
        setOpaque(true);
        addAndMakeVisible(content);
        setResizable(false, false);
        state.addListener(this);
        applyZoom();
    }

    ~ZoomedEditor() override
    {
        state.removeListener(this);
        cancelPendingUpdate();
    }

    void paint(juce::Graphics& graphics) override { graphics.fillAll(uiPanelBackground()); }

    void resizeDockContent(int width, int height) override
    {
        // Prevent childBoundsChanged from forcing an intermediate host resize
        // while the child switches between full editor and compact dock sizes.
        const juce::ScopedValueSetter<bool> guard(synchronisingBounds, true);
        const auto previousDock = captureDockResize();
        const auto previousWidth = content.getWidth();
        const auto previousHeight = content.getHeight();
        content.setResizeLimits(juce::jmin(previousWidth, width),
                                juce::jmin(previousHeight, height),
                                juce::jmax(previousWidth, width),
                                juce::jmax(previousHeight, height));
        content.setSize(width, height);
        content.setResizeLimits(width, content.getMinimumEditorHeight(),
                                width, content.getMaximumEditorHeight());

        const auto targetWidth = scaled(width);
        const auto targetHeight = scaled(height);
        setResizeLimits(juce::jmin(getWidth(), targetWidth),
                        juce::jmin(getHeight(), targetHeight),
                        juce::jmax(getWidth(), targetWidth),
                        juce::jmax(getHeight(), targetHeight));
        setSize(targetWidth, targetHeight);
        updateResizeLimits();
        finishDockResize(previousDock);
    }

    void resized() override
    {
        if (synchronisingBounds || getWidth() <= 0 || getHeight() <= 0) return;
        // The host has no free-resize path. If it nevertheless changes the
        // bounds, restore the dimensions selected by WINDOW WIDTH / HEIGHT.
        const juce::ScopedValueSetter<bool> guard(synchronisingBounds, true);
        const auto previousDock = captureDockResize();
        updateResizeLimits();
        const auto width = scaled(getEditorWidth(content));
        const auto height = scaled(juce::jlimit(content.getMinimumEditorHeight(),
                                                content.getMaximumEditorHeight(), content.getHeight()));
        if (getWidth() != width || getHeight() != height)
            setSize(width, height);
        finishDockResize(previousDock);
    }

private:
    struct DockResizeStart
    {
        juce::Rectangle<int> frame;
        juce::Point<int> editorSize;
    };

    std::optional<DockResizeStart> captureDockResize()
    {
        if (!content.isDockOnly() || getPeer() == nullptr
            || !window_geometry::canMoveNativeWindow(*this)) return std::nullopt;
        const auto frame = window_geometry::getBounds(*this);
        if (frame.isEmpty()) return std::nullopt;
        return DockResizeStart { frame, { getWidth(), getHeight() } };
    }

    bool snapDockResize(const DockResizeStart& previous)
    {
        if (getPeer() == nullptr || !content.isDockOnly()
            || !window_geometry::canMoveNativeWindow(*this)) return false;
        const auto frame = window_geometry::getBounds(*this);
        if (frame.isEmpty() || (frame.getWidth() == previous.frame.getWidth()
                                && frame.getHeight() == previous.frame.getHeight())) return false;
        const auto snapped = window_geometry::snapAfterResize(
            window_geometry::toSnapBounds(previous.frame), window_geometry::toSnapBounds(frame),
            window_geometry::getScreenSnapTargets());
        const juce::Point<int> position { snapped.x, snapped.y };
        if (position != frame.getPosition()) window_geometry::setPosition(*this, position);
        return true;
    }

    void finishDockResize(const std::optional<DockResizeStart>& previous)
    {
        if (!previous || previous->editorSize == juce::Point<int>(getWidth(), getHeight())) return;
        const auto generation = ++dockResizeGeneration;
        if (snapDockResize(*previous)) return;

        // Some VST3 hosts apply the native frame size on a later message-loop
        // turn. Do not move an unchanged frame or override a subsequent drag.
        const juce::Component::SafePointer<ZoomedEditor> safe(this);
        const juce::Point<int> expectedSize { getWidth(), getHeight() };
        juce::Timer::callAfterDelay(50, [safe, start = *previous, generation, expectedSize]
        {
            if (safe == nullptr || safe->dockResizeGeneration != generation
                || !safe->content.isDockOnly() || safe->getPeer() == nullptr
                || juce::Point<int>(safe->getWidth(), safe->getHeight()) != expectedSize
                || window_geometry::getBounds(*safe.getComponent()).getPosition() != start.frame.getPosition()) return;
            safe->snapDockResize(start);
        });
    }

    int scaled(const int pixels) const { return juce::roundToInt(pixels * zoom); }

    void applyZoom()
    {
        const juce::ScopedValueSetter<bool> guard(synchronisingBounds, true);
        const auto previousDock = captureDockResize();
        zoom = shell_editor_ui::zoomStep(state) / 8.0;
        const auto height = juce::jlimit(content.getMinimumEditorHeight(), content.getMaximumEditorHeight(),
            content.getHeight() > 0 ? content.getHeight() : getEditorHeight(content));
        content.setScaleFactor(static_cast<float>(zoom));
        content.setSize(getEditorWidth(content), height);
        updateResizeLimits();
        setSize(scaled(getEditorWidth(content)), scaled(height));
        finishDockResize(previousDock);
        repaint();
    }

    void updateResizeLimits()
    {
        getConstrainer()->setFixedAspectRatio(0.0);
        const auto width = scaled(getEditorWidth(content));
        const auto height = scaled(juce::jlimit(content.getMinimumEditorHeight(),
                                                content.getMaximumEditorHeight(), content.getHeight()));
        // Fixed both ways: a host edge drag cannot change height. The UNIT
        // control changes content first, then the outer window follows.
        setResizeLimits(width, height, width, height);
    }

    void childBoundsChanged(juce::Component* child) override
    {
        if (child == &content && !synchronisingBounds)
        {
            const juce::ScopedValueSetter<bool> guard(synchronisingBounds, true);
            const auto previousDock = captureDockResize();
            updateResizeLimits();
            const auto width = scaled(getEditorWidth(content));
            const auto height = scaled(juce::jlimit(content.getMinimumEditorHeight(), content.getMaximumEditorHeight(),
                                                     content.getHeight()));
            if (getWidth() != width || getHeight() != height)
                setSize(width, height);
            finishDockResize(previousDock);
        }
    }

    void handleAsyncUpdate() override { applyZoom(); }
    void valueTreePropertyChanged(juce::ValueTree& changed, const juce::Identifier& property) override
    {
        if (changed == state && (property == shell_editor_ui::key("zoom_step")
                                 || property == shell_editor_ui::key("editor_columns")))
            triggerAsyncUpdate();
    }
    void valueTreeRedirected(juce::ValueTree&) override { triggerAsyncUpdate(); }

    juce::ValueTree& state;
    AvaAudioProcessorEditor content;
    double zoom = 1.0;
    bool synchronisingBounds = false;
    unsigned int dockResizeGeneration = 0;
};
}

bool AvaAudioProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* AvaAudioProcessor::createEditor()
{
    return new ZoomedEditor(*this);
}
