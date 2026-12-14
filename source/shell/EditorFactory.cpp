#include "Editor.h"
#include "Processor.h"
#include "EditorStateSchema.h"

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
    }

    void resized() override
    {
        if (synchronisingBounds || getWidth() <= 0 || getHeight() <= 0) return;
        // The host has no free-resize path. If it nevertheless changes the
        // bounds, restore the dimensions selected by WINDOW WIDTH / HEIGHT.
        const juce::ScopedValueSetter<bool> guard(synchronisingBounds, true);
        updateResizeLimits();
        const auto width = scaled(getEditorWidth(content));
        const auto height = scaled(juce::jlimit(content.getMinimumEditorHeight(),
                                                content.getMaximumEditorHeight(), content.getHeight()));
        if (getWidth() != width || getHeight() != height)
            setSize(width, height);
    }

private:
    int scaled(const int pixels) const { return juce::roundToInt(pixels * zoom); }

    void applyZoom()
    {
        const juce::ScopedValueSetter<bool> guard(synchronisingBounds, true);
        zoom = shell_editor_ui::zoomStep(state) / 8.0;
        const auto height = juce::jlimit(content.getMinimumEditorHeight(), content.getMaximumEditorHeight(),
            content.getHeight() > 0 ? content.getHeight() : getEditorHeight(content));
        content.setScaleFactor(static_cast<float>(zoom));
        content.setSize(getEditorWidth(content), height);
        updateResizeLimits();
        setSize(scaled(getEditorWidth(content)), scaled(height));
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
            updateResizeLimits();
            const auto width = scaled(getEditorWidth(content));
            const auto height = scaled(juce::jlimit(content.getMinimumEditorHeight(), content.getMaximumEditorHeight(),
                                                     content.getHeight()));
            if (getWidth() != width || getHeight() != height)
                setSize(width, height);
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
