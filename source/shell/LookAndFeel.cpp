#include "Editor.h"
#include "LookAndFeel.h"

namespace
{
constexpr int popupItemHeight = 30;

}

AvaAudioProcessorEditor::AvaLookAndFeel::AvaLookAndFeel()
{
    if (auto typeface = getUiTypeface())
        setDefaultSansSerifTypeface(typeface);

    // Menu windows are created on the desktop before their opacity is decided.
    // An opaque popup colour makes JUCE recreate the heavyweight window as opaque,
    // and macOS shows that fresh window white for a frame before the first paint.
    // A transparent registered colour keeps the window non-opaque; the menu
    // background is still painted fully opaque by drawPopupMenuBackgroundWithOptions.
    setColour(juce::PopupMenu::backgroundColourId, juce::Colours::transparentBlack);
}

juce::Typeface::Ptr AvaAudioProcessorEditor::AvaLookAndFeel::getTypefaceForFont(const juce::Font& font)
{
    if (auto typeface = getUiTypeface())
        return typeface;
    return LookAndFeel_V4::getTypefaceForFont(font);
}

juce::Font AvaAudioProcessorEditor::AvaLookAndFeel::getPopupMenuFont()
{
    return makeUiFont();
}

void AvaAudioProcessorEditor::AvaLookAndFeel::drawPopupMenuBackgroundWithOptions(juce::Graphics& graphics,
                                                                                 const int width,
                                                                                 const int height,
                                                                                 const juce::PopupMenu::Options& options)
{
    const auto bounds = juce::Rectangle<float>(0.0f, 0.0f,
                                                static_cast<float>(width), static_cast<float>(height));
    const juce::Graphics::ScopedSaveState saved(graphics);
    const auto* target = options.getTargetComponent();
    const auto radius = float(defaultUiCornerRadius);
    if (radius > 0) graphics.reduceClipRegion(makeUiCornerPath(bounds, radius));
    if (target != nullptr) paintPluginBackground(graphics);
    else graphics.fillAll(uiGreyLight);
    paintUiFrame(graphics, bounds, uiWhite, 1.0f, radius);
}

int AvaAudioProcessorEditor::AvaLookAndFeel::getPopupMenuBorderSizeWithOptions(const juce::PopupMenu::Options&)
{
    // Items own their frames; an outer inset adds a third pixel beside hover.
    return 0;
}

void AvaAudioProcessorEditor::AvaLookAndFeel::getIdealPopupMenuItemSizeWithOptions(const juce::String& text,
                                                                                   bool isSeparator,
                                                                                   int,
                                                                                   int& idealWidth,
                                                                                   int& idealHeight,
                                                                                   const juce::PopupMenu::Options&)
{
    if (isSeparator)
    {
        idealWidth = 0;
        idealHeight = 2;
        return;
    }

    idealWidth = juce::jmax(80, getTextPixelWidth(makeUiFont(), text) + uiGapDouble);
    idealHeight = popupItemHeight;
}

void AvaAudioProcessorEditor::AvaLookAndFeel::drawPopupMenuItem(juce::Graphics& g,
                                                                const juce::Rectangle<int>& area,
                                                                bool isSeparator,
                                                                bool isActive,
                                                                bool isHighlighted,
                                                                bool isTicked,
                                                                bool hasSubMenu,
                                                                const juce::String& text,
                                                                const juce::String& shortcutKeyText,
                                                                const juce::Drawable* icon,
                                                                const juce::Colour* textColour)
{
    juce::ignoreUnused(hasSubMenu, shortcutKeyText, icon, textColour);

    if (isSeparator)
    {
        g.setColour(uiGreyLight);
        g.fillRect(area.withHeight(1).withCentre(area.getCentre()));
        return;
    }

    const auto itemBounds = area.withSizeKeepingCentre(area.getWidth(),
                                                       juce::jmin(popupItemHeight, area.getHeight()));
    ControlAppearance style;
    style.paint(g,itemBounds);
    paintControlTextButton(g, itemBounds, isActive && isHighlighted, isActive && isTicked, false,
        isActive ? uiGreyLight : uiIndicatorDisabled);
    g.setFont(makeUiFont());
    g.drawText(text, itemBounds.reduced(uiGap, 0), juce::Justification::centred, false);
}

void AvaAudioProcessorEditor::AvaLookAndFeel::drawPopupMenuItemWithOptions(juce::Graphics& g,
                                                                           const juce::Rectangle<int>& area,
                                                                           bool isHighlighted,
                                                                           const juce::PopupMenu::Item& item,
                                                                           const juce::PopupMenu::Options& options)
{
    juce::ignoreUnused(options);
    drawPopupMenuItem(g, area, item.isSeparator, item.isEnabled, isHighlighted, item.isTicked,
                      item.subMenu != nullptr, item.text, {}, nullptr, nullptr);
}

void AvaAudioProcessorEditor::AvaLookAndFeel::drawTextEditorOutline(juce::Graphics& g,int width,int height,juce::TextEditor& editor)
{
    if(!editor.isEnabled()) return;
    ControlAppearance style;
    style.frameColour=editor.findColour(juce::TextEditor::outlineColourId);
    style.paintFrame(g,juce::Rectangle<int>(0,0,width,height));
}
