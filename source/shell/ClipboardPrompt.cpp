#include "Prompt.h"
#include "Controls.h"
#include "DisclosureAnimation.h"

#include <optional>
#include <utility>

namespace
{
class ClipboardPrompt final : public PromptComponent
{
public:
    ClipboardPrompt(juce::Rectangle<int> anchor, bool canCopy, bool canPaste,
                    std::function<void(bool)> onSelectIn, std::function<void()> onCloseIn)
        : anchorBounds(anchor), onSelect(std::move(onSelectIn)), onClose(std::move(onCloseIn))
    {
        getProperties().set("preserveUnderlyingHover", true);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);

        viewport.setOpaque(false);
        viewport.setViewedComponent(&content, false);
        viewport.setScrollBarsShown(false, true, false, false);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
        viewport.setWantsKeyboardFocus(false);
        viewport.setMouseClickGrabsKeyboardFocus(false);
        panel.addAndMakeVisible(viewport);
        panel.setInterceptsMouseClicks(false, true);
        addAndMakeVisible(panel);

        const auto configure = [this](BoxTextButton& button, const char* label, bool enabled, bool paste)
        {
            button.setButtonText(label);
            button.setEnabled(enabled);
            button.setTextJustification(juce::Justification::centred);
            button.getProperties().set("singleLineText", true);
            button.getProperties().set("textContentInset", 0);
            button.getProperties().set("controlHelp", paste ? "PASTE. INSERTS CLIPBOARD TEXT."
                                                            : "COPY. COPIES THE SELECTED TEXT.");
            button.onClick = [this, paste]
            {
                if (closing) return;
                pendingPaste = paste;
                close();
            };
            content.addAndMakeVisible(button);
        };
        configure(copyButton, "CP", canCopy, false);
        configure(pasteButton, "PST", canPaste, true);

        reveal.onUpdate = [this]
        {
            panel.setAlpha(float(reveal.value()));
            if (closing && !reveal.isRunning()) completeClose();
        };
    }

    void resized() override
    {
        const auto visible = getLocalBounds().reduced(getUiGap(*this));
        const auto size = getCompactControlSize(*this);
        const auto gap = getUiGap(*this);
        const auto contentWidth = 2 * size + gap;
        const auto barHeight = contentWidth > visible.getWidth() ? viewport.getScrollBarThickness() : 0;
        auto bounds = juce::Rectangle<int>(juce::jmin(visible.getWidth(), contentWidth), size + barHeight);
        bounds.setCentre(anchorBounds.getCentre());
        panel.setBounds(bounds.constrainedWithin(visible));
        viewport.setBounds(panel.getLocalBounds());
        content.setSize(contentWidth, size);
        copyButton.setBounds(0, 0, size, size);
        pasteButton.setBounds(size + gap, 0, size, size);
        if (!animationStarted && !visible.isEmpty())
        {
            animationStarted = true;
            reveal.setExpanded(true);
        }
        panel.setAlpha(float(reveal.value()));
    }

    void mouseDown(const juce::MouseEvent& event) override
    {
        if (!panel.getBounds().contains(event.getPosition())) close();
    }

private:
    void close()
    {
        if (closing) return;
        closing = true;
        reveal.setExpanded(false);
        if (!reveal.isRunning()) completeClose();
    }

    void completeClose()
    {
        if (closePending) return;
        requestPromptClose(*this, closePending, onClose);
        // Applying a paste can rebuild the editor, so run it after dismissal.
        if (pendingPaste.has_value() && onSelect)
            juce::MessageManager::callAsync([callback = std::move(onSelect), paste = *pendingPaste]
            {
                callback(paste);
            });
    }

    juce::Rectangle<int> anchorBounds;
    std::function<void(bool)> onSelect;
    std::function<void()> onClose;
    std::optional<bool> pendingPaste;
    juce::Component panel, content;
    UiScrollViewport viewport;
    BoxTextButton copyButton, pasteButton;
    DisclosureAnimation reveal;
    bool animationStarted = false, closing = false, closePending = false;
};
}

std::unique_ptr<PromptComponent> makeClipboardPrompt(juce::Rectangle<int> anchorBounds,
                                                      bool canCopy, bool canPaste,
                                                      std::function<void(bool)> onSelect,
                                                      std::function<void()> onClose)
{
    return std::make_unique<ClipboardPrompt>(anchorBounds, canCopy, canPaste,
                                             std::move(onSelect), std::move(onClose));
}
