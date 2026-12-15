#include "Controls.h"
#include "ValueEditor.h"
#include "Prompt.h"
#include "Editor.h"
#include "ChoiceControl.h"
#include "ParameterControl.h"

void repaintValueOverlay(juce::Component& component)
{
    // The editor owns the indicator overlay. A single dirty rectangle is
    // sufficient for uncached children; independently buffered children still
    // need their own invalidation before the editor's image is refreshed.
    auto* editor = component.findParentComponentOfClass<AvaAudioProcessorEditor>();
    auto* field = component.findParentComponentOfClass<ParameterField>();
    const bool embedded = bool(component.getProperties().getWithDefault("embeddedControlButton", false));
    auto* owner = dynamic_cast<ParameterField*>(&component);
    if (owner == nullptr && embedded) owner = field;
    std::vector<juce::Component*> sources { &component };
    if (owner != nullptr)
        for (auto* child : owner->getChildren())
            if (auto* value = dynamic_cast<ValueBoxComponent*>(child)) sources.push_back(value);

    if (editor != nullptr)
    {
        auto* repaintSource = field != nullptr && embedded
            ? static_cast<juce::Component*>(field) : &component;
        auto dirty = editor->getLocalArea(repaintSource, repaintSource->getLocalBounds().expanded(4));
        bool separateInvalidation = false;
        for (auto* source : sources)
        {
            dirty = dirty.getUnion(editor->getLocalArea(source, source->getLocalBounds()));
            for (auto* ancestor = source; ancestor != nullptr && ancestor != editor;
                 ancestor = ancestor->getParentComponent())
                if (ancestor->getCachedComponentImage() != nullptr
                    && !ava::ui_pixel_context::isScrollPaintHook(*ancestor))
                {
                    separateInvalidation = true;
                    break;
                }
        }
        if (!separateInvalidation)
        {
            editor->repaint(dirty);
            return;
        }
    }
    for (auto* source : sources)
    {
        source->repaint();
    }
    if (editor != nullptr)
    {
        auto* repaintSource = field != nullptr && embedded
            ? static_cast<juce::Component*>(field) : &component;
        editor->repaint(editor->getLocalArea(repaintSource, repaintSource->getLocalBounds().expanded(4)));
    }
}


void repaintViewportShadowOverlay(juce::Component& viewport)
{
    // The owner may be nested several levels down (e.g. a scrollable row in a
    // module editor). Invalidate the entire viewport clip in editor coordinates
    // so both the old and new shadow positions are repainted after scrolling.
    if (auto* editor = viewport.findParentComponentOfClass<AvaAudioProcessorEditor>())
    {
        editor->repaint(editor->getLocalArea(&viewport, viewport.getLocalBounds()).expanded(14));
    }
}
