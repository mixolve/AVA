#pragma once
#include "Controls.h"
#include "Theme.h"
#include "ValueRange.h"
#include "PointerInput.h"

class AnaValueEditor final : public AnaCopyPasteTextEditor, private juce::Slider::Listener
{
public:
    AnaValueEditor()
    {
        juce::Desktop::getInstance().addGlobalMouseListener(&external);
    }
    ~AnaValueEditor() override
    {
        juce::Desktop::getInstance().removeGlobalMouseListener(&external);
        if (target != nullptr) target->removeListener(this);
    }

    void setNumericControl(juce::Slider* control)
    {
        if (target != nullptr) target->removeListener(this);
        target = control;
        if (target != nullptr) target->addListener(this);
    }

    void setIndicatorAnchor(juce::Component* anchor) { indicatorAnchor=anchor; }
    bool beginIndicatorDrag(const juce::MouseEvent& event)
    {
        const auto bounds=indicatorAnchor!=nullptr
            ? getLocalArea(indicatorAnchor,indicatorAnchor->getLocalBounds()) : getLocalBounds();
        if(target==nullptr) return false;
        if(!indicator.begin(event,bounds,*target)) return false;
        dragTarget=event.originalComponent;
        return true;
    }
    bool isIndicatorDragging() const { return indicator.isActive(); }

    std::function<void()> onBackgroundClick;
    bool canModalEventBeSentToComponent(const juce::Component* component) override
    {
        if (ana::ui::isEmptyEditorBackground(component)) return true;
        if (isIndicatorDragging() && component==dragTarget.getComponent()) return true;
        if (target==nullptr) return false;
        const auto bounds=indicatorAnchor!=nullptr
            ? getLocalArea(indicatorAnchor,indicatorAnchor->getLocalBounds()) : getLocalBounds();
        return AnaValueRange::markerBounds(bounds,*target).contains(
            getLocalPoint(nullptr,juce::Desktop::getMousePosition()));
    }
    void inputAttemptWhenModal() override
    {
        auto* clicked = ana::ui::componentAtPointer(*this);
        if (ana::ui::isEmptyEditorBackground(clicked) && onBackgroundClick)
        {
            onBackgroundClick();
            return;
        }
        grabKeyboardFocus();
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        const bool outside = event.originalComponent != this && !isParentOf(event.originalComponent);
        // A popup gesture on another control must not open this one's menu.
        // Popup gestures on this editor must not start value drags or resets.
        if (event.mods.isPopupMenu())
        {
            if (!outside) AnaCopyPasteTextEditor::mouseDown(event);
            return;
        }
        if (beginIndicatorDrag(event)) return;
        if (event.originalComponent != this && !isParentOf(event.originalComponent))
        {
            const auto* clicked = event.originalComponent;
            if (event.mods.isLeftButtonDown() && onBackgroundClick
                && ana::ui::isEmptyEditorBackground(clicked))
                onBackgroundClick();
            return;
        }
        AnaCopyPasteTextEditor::mouseDown(event);
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (!isIndicatorDragging()) { AnaCopyPasteTextEditor::mouseDrag(event); return; }
        juce::Component::SafePointer<AnaValueEditor> safeThis(this);
        indicator.drag(event);
        if (safeThis != nullptr && event.mouseWasDraggedSinceMouseDown())
        {
            setText(target->getTextFromValue(target->getValue()), false);
            selectAll();
        }
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (isIndicatorDragging()) { indicator.end(); dragTarget=nullptr; return; }
        AnaCopyPasteTextEditor::mouseUp(event);
    }

    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        // Editing text never turns a wheel event into a parameter gesture.
        if(target==nullptr) AnaCopyPasteTextEditor::mouseWheelMove(event,wheel);
    }

private:
    class ExternalListener final : public juce::MouseListener
    {
    public:
        explicit ExternalListener(AnaValueEditor& editor) : owner(editor) {}
        bool accepts(const juce::MouseEvent& e) const
        {
            return !ava::manual_text::isPresentationTarget(e.originalComponent)
                && owner.isShowing() && e.originalComponent != nullptr && e.originalComponent != &owner
                && !owner.isParentOf(e.originalComponent)
                && e.originalComponent->getTopLevelComponent() == owner.getTopLevelComponent();
        }
        void mouseDown(const juce::MouseEvent& e) override
        { if (accepts(e)) owner.mouseDown(e.getEventRelativeTo(&owner)); }
        void mouseDrag(const juce::MouseEvent& e) override
        { if (accepts(e) && owner.isIndicatorDragging()) owner.mouseDrag(e.getEventRelativeTo(&owner)); }
        void mouseUp(const juce::MouseEvent& e) override
        { if (accepts(e) && owner.isIndicatorDragging()) owner.mouseUp(e.getEventRelativeTo(&owner)); }
    private:
        AnaValueEditor& owner;
    } external { *this };
    void sliderValueChanged(juce::Slider*) override
    {
        if (auto* parent = getParentComponent()) parent->repaint(getBounds().expanded(0, 4));
        else repaint();
    }

    juce::Component::SafePointer<juce::Slider> target;
    juce::Component::SafePointer<juce::Component> indicatorAnchor;
    juce::Component::SafePointer<juce::Component> dragTarget;
    AnaValueRange indicator;
};
