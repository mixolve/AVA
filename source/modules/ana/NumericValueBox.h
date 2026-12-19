#pragma once
#include "ValueEditor.h"
#include "NumericTextRaster.h"
#include "../../shell/HostSlotGesture.h"
#include <optional>

class AnaNumericValueBox final : public juce::Component, private juce::Slider::Listener
{
public:
    explicit AnaNumericValueBox(juce::Slider& slider) : target(slider)
    {
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        target.addListener(this);
        juce::Desktop::getInstance().addGlobalMouseListener(&external);
    }
    ~AnaNumericValueBox() override
    {
        juce::Desktop::getInstance().removeGlobalMouseListener(&external);
        target.removeListener(this);
        hideEditor(true);
    }
    void setDiscreteChoiceCount(int count)
    {
        choiceCount=count;
        resized(); repaint();
    }
    std::function<void()> onInteractionBegin;
    void setIntegerParameter(bool isInteger) noexcept { integerParameter = isInteger; }
    void cancelGesture() { direct.end(); pressed=false; }
    void setNumericControlEnabled(bool enabled) { numeric=enabled; resized(); repaint(); }
    void setInteractionEnabled(bool enabled)
    {
        if (interactive == enabled) return;
        if (!enabled) { cancelGesture(); hideEditor(true); }
        interactive=enabled;
        repaint();
    }
    void paint(juce::Graphics& g) override
    {
        const auto editing = editor != nullptr;
        const auto hoverAmount = editing ? 0.0f : hover.amount(interactive && ana::ui::isMouseHovering(*this));
        AnaControlAppearance(false, hoverAmount, editing).paintBackground(g, getLocalBounds());
    }
    void paintOverChildren(juce::Graphics& g) override
    {
        ava::manual_text::Scope manualText(*this);
        const auto editing=editor!=nullptr;
        AnaControlAppearance style(false,editing?0.0f:hover.amount(interactive && ana::ui::isMouseHovering(*this)),editing);
        style.paintFrame(g,getLocalBounds());
        if(editor) return;
        const auto text=ana_uppercaseText(displayTextProvider?displayTextProvider():target.getTextFromValue(target.getValue()));
        const auto textBounds=getLocalBounds().reduced(ana::ui::gap.pixels(),0);
        textRaster.prepare(text,getLocalBounds(),textBounds,
            g.getInternalContext().getPhysicalPixelScaleFactor());
        g.setFont(ana::ui::makeFont()); g.setColour(interactive?style.contentColour():ana::ui::light);
        textRaster.draw(g);

    }
    void resized() override
    {
        if (editor != nullptr)
        {
            editor->toFront(false);
            ana::ui::alignInlineEditorText(*editor, getLocalBounds(),
                getLocalBounds().getCentreY() + ana::ui::readoutVerticalOffset());
        }
    }
    void visibilityChanged() override
    { if(!isShowing()) { cancelGesture(); hideEditor(true); } }
    void enablementChanged() override { setInteractionEnabled(isEnabled()); }
    void mouseExit(const juce::MouseEvent&) override
    {
        pressed=false; repaint();
    }
    void mouseDown(const juce::MouseEvent& event) override
    {
        if (HostSlotGesture::matches(event.mods))
        {
            if (event.originalComponent != this) return;
            if (onInteractionBegin) onInteractionBegin();
            slotGesture.begin(*this, event, getLocalBounds(),
                interactive && editor == nullptr ? HostSlotAssignmentScope::forComponent(*this) : HostSlotGesture::Assignment{});
            return;
        }
        if (onInteractionBegin) onInteractionBegin();
        if (canAdjust() && event.mods.isCtrlDown()
            && direct.begin(event.getEventRelativeTo(this), getLocalBounds(), target)) return;
        if (event.originalComponent != this || event.mods.isCtrlDown()) return;
        pressed = interactive && event.mods.isLeftButtonDown();
    }
    void mouseDrag(const juce::MouseEvent& event) override
    {
        if (slotGesture.isActive() || !direct.isActive()) return;
        if (event.mods.isCtrlDown()) direct.drag(event); else direct.end();
    }
    void mouseUp(const juce::MouseEvent& event) override
    {
        if (slotGesture.finish(*this, event)) return;
        if (direct.isActive()) { direct.end(); return; }
        if (event.originalComponent != this) return;
        const auto clicked = pressed && contains(event.getPosition()) && !event.mouseWasDraggedSinceMouseDown();
        pressed = false;
        if (clicked) { if (onClick) onClick(); else showEditor(); }
    }
    void mouseWheelMove(const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel) override
    {
        // Use the wheel/trackpad gesture for adjustable values:
        // ordinary wheels use Y, and trackpads use the dominant X/Y axis.
        const auto local = event.getEventRelativeTo(this);
        const bool inside = getLocalBounds().contains(local.getPosition());
        const bool canWheelAdjust = interactive && isEnabled() && isShowing()
            && !isCurrentlyBlockedByAnotherModalComponent() && editor == nullptr
            && !direct.isActive() && !pressed
            && numeric && choiceCount == 0 && !integerParameter && !isTwoPositionDiscrete()
            && target.getMaximum() > target.getMinimum()
            && !event.mods.isCtrlDown() && !event.mods.isAltDown() && !event.mods.isCommandDown()
            && inside;
        if (!canWheelAdjust)
        {
            // Do not turn a wheel over another control into a parameter edit.
            if (event.originalComponent == this)
                juce::Component::mouseWheelMove(event, wheel);
            return;
        }

        const auto delta = std::abs(wheel.deltaX) > std::abs(wheel.deltaY)
            ? wheel.deltaX : wheel.deltaY;
        if (delta == 0.0f) return;

        if (onInteractionBegin) onInteractionBegin(); // Refresh dynamic parameter bindings.

        const auto railTravel = getWidth() - 4;
        // One wheel delta equals 1/4 of an 80px
        // control's drag, with exactly the same Shift fine-adjustment factor.
        const auto increment = double(delta) * (80.0 / 4.0)
            * (event.mods.isShiftDown() ? 0.1 : 1.0)
            / (4.0 * juce::jmax(1, railTravel));
        if (increment == 0.0) return;

        const auto position = juce::jlimit(0.0, 1.0,
            AnaValueRange::rangePosition(target) + increment);
        const auto value = AnaValueRange::valueAt(target, position);
        if (juce::approximatelyEqual(value, target.getValue())) return;
        juce::Slider::ScopedDragNotification gesture(target);
        target.setValue(value, juce::sendNotificationSync);
    }
    void showEditor()
    {
        if(!interactive || !isEnabled() || editor || choiceCount>0) return;
        if (auto* text = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()))
            if (getTopLevelComponent()->isParentOf(text) && text->getComponentID() != "settings-search-input")
            {
                text->grabKeyboardFocus();
                return;
            }
        hover.inherit(false);
        editor=std::make_unique<AnaValueEditor>();
        editor->setIndicatorAnchor(this);
        if(numeric) editor->setNumericControl(&target);
        editor->setFont(ana::ui::makeFont());
        editor->setJustification(juce::Justification::centred);
        editor->setColour(juce::TextEditor::textColourId,ana::ui::white);
        editor->setColour(juce::TextEditor::backgroundColourId,juce::Colours::transparentBlack);
        editor->setColour(juce::TextEditor::outlineColourId,juce::Colours::transparentBlack);
        editor->setColour(juce::TextEditor::focusedOutlineColourId,juce::Colours::transparentBlack);
        editor->setText(target.getTextFromValue(target.getValue()),false);
        editor->onReturnKey=[this] { hideEditor(false); };
        editor->onEscapeKey=[this] { hideEditor(true); };
        editor->onBackgroundClick=[this] { hideEditor(editor->getText().trim().isEmpty()); };
        addAndMakeVisible(*editor); resized();
        editor->enterModalState(true,nullptr,false); editor->selectAll();
        sliderValueChanged(&target);
    }
    void hideEditor(bool discard)
    {
        if(!editor) return;
        auto closing=std::move(editor);
        const auto text=closing->getText();
        closing->exitModalState(0); closing->setVisible(false);
        hover.inherit(interactive && ana::ui::isMouseHovering(*this));
        if(!discard && text != target.getTextFromValue(target.getValue()))
        {
            juce::Slider::ScopedDragNotification gesture(target);
            target.setValue(juce::jlimit(target.getMinimum(),target.getMaximum(),target.getValueFromText(text)),
                            juce::sendNotificationSync);
        }
        resized();
        sliderValueChanged(&target);
    }
    static void paintRangeIndicators(juce::Graphics& g,juce::Component& root)
    {
        const juce::Graphics::ScopedSaveState saved(g);
        const auto exclude=[&](const auto& self,juce::Component& c)->void
        {
            if(bool(c.getProperties()["rangeIndicatorOccluder"]))
            {
                auto bounds=root.getLocalArea(&c,c.getLocalBounds());
                for(auto* parent=c.getParentComponent();parent && parent!=&root;parent=parent->getParentComponent())
                    bounds=bounds.getIntersection(root.getLocalArea(parent,parent->getLocalBounds()));
                g.excludeClipRegion(bounds); return;
            }
            for(auto* child:c.getChildren()) if(child->isVisible()) self(self,*child);
        };
        exclude(exclude,root);
        const auto visit=[&](const auto& self,juce::Component& c)->void
        {
            const juce::Graphics::ScopedSaveState clip(g);
            if(dynamic_cast<juce::Viewport*>(&c))
            {
                const auto bounds=root.getLocalArea(&c,c.getLocalBounds());
                g.reduceClipRegion(bounds.withTop(bounds.getY()-4));
            }
            if(auto* field=dynamic_cast<AnaNumericValueBox*>(&c))
            {
                if(field->numeric && field->markerVisible())
                    AnaValueRange::paint(g,root.getLocalArea(field,field->getLocalBounds()),field->target,
                        field->interactive?ana::ui::white:ana::ui::light);
                return;
            }
            for(auto* child:c.getChildren()) if(child->isVisible()) self(self,*child);
        };
        visit(visit,root);
    }
    std::function<juce::String()> displayTextProvider;
    std::function<void()> onClick;
private:
    bool isTwoPositionDiscrete() const
    {
        if (choiceCount == 2) return true;
        // A slider can represent exactly two discrete choices even when no
        // explicit choice count was supplied (e.g. a stepped 0/1 parameter).
        if (choiceCount > 0) return false;
        const auto range = target.getNormalisableRange();
        return range.interval > 0.0 && range.end > range.start
            && range.end - range.start <= range.interval * (1.0 + 1.0e-6);
    }
    bool markerVisible() const
    {
        if(!isShowing()) return false;
        for(auto* parent=getParentComponent();parent;parent=parent->getParentComponent())
            if(auto* viewport=dynamic_cast<juce::Viewport*>(parent))
            {
                const auto y=viewport->getLocalArea(this,getLocalBounds()).getY();
                if(y<0 || y>=viewport->getHeight()) return false;
            }
        return true;
    }
    bool canAdjust() const
    {
        return interactive && numeric && !editor && markerVisible()
            && juce::Component::getCurrentlyModalComponent()==nullptr;
    }
    void sliderValueChanged(juce::Slider*) override
    {
        auto* root=getTopLevelComponent();
        root->repaint(root->getLocalArea(this,getLocalBounds().expanded(0,4)));
    }
    class ExternalListener final : public juce::MouseListener
    {
    public:
        explicit ExternalListener(AnaNumericValueBox& field):owner(field) {}
        bool accepts(const juce::MouseEvent& e) const
        { return !ava::manual_text::isPresentationTarget(e.originalComponent) && owner.isShowing() && e.originalComponent && e.originalComponent!=&owner && !owner.isParentOf(e.originalComponent)
            && e.originalComponent->getTopLevelComponent()==owner.getTopLevelComponent(); }
        void mouseDown(const juce::MouseEvent& e) override { if(e.mods.isCtrlDown() && !e.mods.isShiftDown() && accepts(e)) owner.mouseDown(e); }
        void mouseDrag(const juce::MouseEvent& e) override { if(owner.direct.isActive() && accepts(e)) owner.mouseDrag(e); }
        void mouseUp(const juce::MouseEvent& e) override { if(owner.direct.isActive() && accepts(e)) owner.mouseUp(e); }
        void mouseWheelMove(const juce::MouseEvent& e,const juce::MouseWheelDetails& w) override
        { if(accepts(e)) owner.mouseWheelMove(e,w); }
    private: AnaNumericValueBox& owner;
    } external { *this };
    HostSlotGesture slotGesture;
    int choiceCount=0;
    AnaNumericTextRaster textRaster;
    juce::Slider& target;
    AnaValueRange direct;
    std::unique_ptr<AnaValueEditor> editor;
    AnaHoverAnimation hover { *this };
    bool integerParameter = false;
    bool numeric=true,interactive=true,pressed=false;
};
