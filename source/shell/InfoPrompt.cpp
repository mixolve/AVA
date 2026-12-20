#include "Prompt.h"
#include "ChoiceControl.h"
#include "ViewportScrollControl.h"
#include "Style.h"
#include <BinaryData.h>

#include <utility>

// Local markdown link parser and link-row implementation used only by this prompt.
namespace
{
struct MarkdownLink
{
    juce::String label;
    juce::String url;
};

juce::URL createOfflineDocumentUrl(const char* fileName, const void* data, const size_t dataSize)
{
    const auto documentDirectory = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                       .getChildFile("mixolve-ava");

    if (documentDirectory.createDirectory().failed())
        return {};

    const auto documentFile = documentDirectory.getChildFile(fileName);
    documentFile.setReadOnly(false);

    if (data == nullptr && dataSize != 0)
        return {};

    if (dataSize == 0)
    {
        // JUCE replaceWithData with 0 bytes deletes the target instead of
        // writing; an empty document must still open as an empty file.
        if (! documentFile.replaceWithText({}))
            return {};
    }
    else if (! documentFile.replaceWithData(data, dataSize))
        return {};

    documentFile.setReadOnly(true);
    return juce::URL(documentFile);
}

juce::String getDisplayNameFromUrl(const juce::String& urlText)
{
    auto displayName = urlText.trim();

    if (displayName.startsWithIgnoreCase("https://"))
        displayName = displayName.substring(8);
    else if (displayName.startsWithIgnoreCase("http://"))
        displayName = displayName.substring(7);

    return displayName.upToFirstOccurrenceOf("/", false, false).trim();
}

MarkdownLink parseMarkdownLinkLine(const juce::String& line)
{
    MarkdownLink link;
    const auto trimmed = line.trim();

    if (trimmed.startsWithChar('['))
    {
        const auto labelEnd = trimmed.indexOfChar(']');
        const auto openParen = trimmed.indexOfChar('(');
        const auto closeParen = trimmed.lastIndexOfChar(')');

        if (labelEnd > 1 && openParen > labelEnd && closeParen > openParen)
        {
            link.label = trimmed.substring(1, labelEnd).trim();
            link.url = trimmed.substring(openParen + 1, closeParen).trim();
            return link;
        }
    }

    if (trimmed.startsWithIgnoreCase("https://") || trimmed.startsWithIgnoreCase("http://"))
    {
        link.label = getDisplayNameFromUrl(trimmed);
        link.url = trimmed;
    }

    return link;
}

void paintAboutText(juce::Graphics& graphics, juce::Component& owner,
                    const juce::TextLayout& layout)
{
    const auto area = owner.getLocalBounds().toFloat();
    const auto zone = juce::Justification(juce::Justification::centred)
        .appliedToRectangle(juce::Rectangle<float>(layout.getWidth(), layout.getHeight()), area)
        .getSmallestIntegerContainer();
    graphics.setColour(ava::ui_svg::strokeColourFor(ava::ui_svg::Element::controlFrame, uiGreyLight));
    graphics.fillRect(zone.expanded(getUiGap(owner), 0));
    layout.draw(graphics, zone.toFloat());
}

class MarkdownLinkRow final : public juce::Component
{
public:
    MarkdownLinkRow(juce::String text, juce::String urlText, juce::Font rowFont = makeUiFont())
        : linkButton(std::move(text),
                     urlText.startsWithIgnoreCase("ava-licenses://")
                         ? juce::URL {}
                         : juce::URL(urlText))
    {
        setOpaque(false);
        setPaintingIsUnclipped(true);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
        setInterceptsMouseClicks(false, true);

        const auto linkFont = std::move(rowFont);
        linkButton.setFont(linkFont, false);
        linkButton.setJustificationType(juce::Justification::centred);
        // Keep the native hyperlink hit target and custom text rendering.
        linkButton.setColour(juce::HyperlinkButton::textColourId, juce::Colours::transparentBlack);
        juce::AttributedString attributed(linkButton.getButtonText());
        attributed.setFont(linkFont);
        attributed.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
        attributed.setJustification(juce::Justification::centred);
        textLayout.createLayout(attributed, 10000.0f);
        linkButton.setMouseClickGrabsKeyboardFocus(false);
        linkButton.setWantsKeyboardFocus(false);
        linkButton.setSize(1, rowHeight);
        linkButton.changeWidthToFitText();

        if (urlText.startsWithIgnoreCase("ava-licenses://"))
        {
            linkButton.onClick = []
            {
                const auto licensesUrl = createOfflineDocumentUrl(
                    "licenses.md", BinaryData::licenses_md,
                    static_cast<size_t>(BinaryData::licenses_mdSize));

                if (licensesUrl.isWellFormed())
                    licensesUrl.launchInDefaultBrowser();
            };
        }

        // Links explain themselves: no URL tooltip and no hint.
        linkButton.setTooltip({});
        addAndMakeVisible(linkButton);
    }

    void paint(juce::Graphics& graphics) override
    {
        paintAboutText(graphics, *this, textLayout);
    }

    void resized() override
    {
        const auto buttonBounds = linkButton.getBounds().withCentre(getLocalBounds().getCentre());
        linkButton.setBounds(buttonBounds);
    }

private:
    juce::HyperlinkButton linkButton;
    juce::TextLayout textLayout;
};

}

namespace
{

class AboutTextRow final : public juce::Component,
                               public juce::SettableTooltipClient
{
public:
    explicit AboutTextRow(juce::String textIn) : text(std::move(textIn))
    {
        setOpaque(false);
        setPaintingIsUnclipped(true);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
    }

    void setText(const juce::String& newText)
    {
        text = newText;
        cachedWidth = -1;
        repaint();
    }

    int getPreferredHeight(const int width) const
    {
        updateLayout(width);
        return juce::jmax(rowHeight, juce::roundToInt(layout.getHeight()));
    }

    void paint(juce::Graphics& graphics) override
    {
        updateLayout(getWidth());
        paintAboutText(graphics, *this, layout);
    }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!event.mods.isPopupMenu() && getLocalBounds().contains(event.getPosition())
            && onClick != nullptr)
            onClick();
    }

    std::function<void()> onClick;

private:
    void updateLayout(const int width) const
    {
        // The parent document already provides horizontal padding.  Do not
        // subtract a second one: long email / language labels were wrapping
        // to fragments even with unused space to their sides.
        const auto contentWidth = juce::jmax(1, width);

        if (cachedWidth == contentWidth)
            return;

        juce::AttributedString attributed(text);
        attributed.setFont(makeUiFont());
        attributed.setColour(ava::ui_svg::textColourFor(ava::ui_svg::ColourSource::artwork));
        attributed.setJustification(juce::Justification::centred);
        attributed.setWordWrap(juce::AttributedString::byWord);

        layout.createLayout(attributed, static_cast<float>(contentWidth));
        cachedWidth = contentWidth;
    }

    juce::String text;
    mutable juce::TextLayout layout;
    mutable int cachedWidth = -1;
};

// The bundled Ko-fi QR code; clicking it opens the same page as scanning it.
class AboutQrRow final : public juce::Component
{
public:
    explicit AboutQrRow(const juce::String& urlText)
        : url(urlText),
          image(juce::ImageCache::getFromMemory(BinaryData::kofiqr_png, BinaryData::kofiqr_pngSize))
    {
        setMouseCursor(juce::MouseCursor::PointingHandCursor);
        setWantsKeyboardFocus(false);
        setMouseClickGrabsKeyboardFocus(false);
    }

    int getPreferredHeight(int width) const
    {
        const auto largest = 3 * getSquareControlSize(*this);
        return juce::jmin(width, limit > 0 ? juce::jmin(limit, largest) : largest);
    }
    // Zero keeps the full size; the page lowers it to fit everything.
    void setHeightLimit(int newLimit) { limit = newLimit; }

    void paint(juce::Graphics& graphics) override
    {
        graphics.setImageResamplingQuality(juce::Graphics::highResamplingQuality);
        graphics.drawImage(image, getImageBounds().toFloat());
    }

    bool hitTest(int x, int y) override { return getImageBounds().contains(x, y); }

    void mouseUp(const juce::MouseEvent& event) override
    {
        if (!event.mods.isPopupMenu() && getImageBounds().contains(event.getPosition()))
            url.launchInDefaultBrowser();
    }

private:
    int limit = 0;
    juce::Rectangle<int> getImageBounds() const
    {
        const auto side = juce::jmin(getWidth(), getHeight());
        return getLocalBounds().withSizeKeepingCentre(side, side);
    }

    juce::URL url;
    juce::Image image;
};

class AboutDocument final : public juce::Component
{
public:
    explicit AboutDocument(juce::String markdownText)
    {
        setOpaque(true);
        setWantsKeyboardFocus(true);
        setMouseClickGrabsKeyboardFocus(false);
        setInterceptsMouseClicks(true, true);

        for (const auto& line : juce::StringArray::fromLines(markdownText))
        {
            const auto trimmed = line.trim();

            if (trimmed.isEmpty())
                continue;

            if (trimmed.startsWith("![kofi-qr]("))
            {
                auto qr = std::make_unique<AboutQrRow>(
                    trimmed.fromFirstOccurrenceOf("](", false, false).upToLastOccurrenceOf(")", false, false));
                contentRows.push_back(qr.get());
                qrRow = std::move(qr);
                continue;
            }

            const auto link = parseMarkdownLinkLine(trimmed);

            if (link.url.isNotEmpty())
            {
                auto linkRow = std::make_unique<MarkdownLinkRow>(link.label, link.url, makeUiFont());
                contentRows.push_back(linkRow.get());
                linkRows.push_back(std::move(linkRow));
                continue;
            }

            auto label = std::make_unique<AboutTextRow>(trimmed);

            if (trimmed.containsChar('@'))
            {
                juce::String address;

                for (const auto& token : juce::StringArray::fromTokens(trimmed, " \t", ""))
                {
                    if (! token.containsChar('@'))
                        continue;

                    address = token.trimCharactersAtStart("(").trimCharactersAtEnd("),.;:");
                    break;
                }

                if (address.isNotEmpty())
                {
                    label->setMouseCursor(juce::MouseCursor::PointingHandCursor);
                    juce::Component::SafePointer<AboutTextRow> safeLabel(label.get());
                    label->onClick = [safeLabel, email = address.toLowerCase(),
                                      original = trimmed, token = address]
                    {
                        juce::SystemClipboard::copyTextToClipboard(email);

                        if (safeLabel == nullptr)
                            return;

                        // Monospace font: centre COPIED in the address slot so the line stays put.
                        const auto padTotal = juce::jmax(0, token.length() - juce::String("COPIED").length());
                        const auto leftPad = padTotal / 2;
                        const auto copied = juce::String::repeatedString(" ", leftPad) + "COPIED"
                            + juce::String::repeatedString(" ", padTotal - leftPad);
                        safeLabel->setText(original.replace(token, copied));
                        juce::Timer::callAfterDelay(1200, [safeLabel, original]
                        {
                            if (safeLabel != nullptr)
                                safeLabel->setText(original);
                        });
                    };
                }
            }

            contentRows.push_back(label.get());
            textRows.push_back(std::move(label));
        }

        for (auto* row : contentRows)
            addAndMakeVisible(row);

    }

    // Shrinks the QR code, down to a still scannable size, so the page fits.
    void fitQr(int width, int available)
    {
        if (qrRow == nullptr) return;
        qrRow->setHeightLimit(0);
        const auto excess = getPreferredHeight(width) - available;
        if (excess <= 0) return;
        const auto side = getSquareControlSize(*this);
        const auto wanted = 3 * side - excess;
        // If even the smallest code cannot make it fit, the page scrolls at full size.
        if (wanted >= side * 3 / 2) qrRow->setHeightLimit(wanted);
    }

    int getPreferredHeight(int width) const
    {
        int height = getUiGap(*this) * 2;
        const auto contentWidth = juce::jmax(1, width - getUiGap(*this) * 2);
        for (auto* row : contentRows)
            height += getRowHeight(*row, contentWidth) + getUiGap(*this);
        return height - (contentRows.empty() ? 0 : getUiGap(*this));
    }

    void paint(juce::Graphics& graphics) override
    {
        paintPluginBackground(graphics, getLocalBounds());
    }

    void resized() override
    {
        auto bounds = getLocalBounds().reduced(getUiGap(*this));
        for (auto* row : contentRows)
        {
            row->setBounds(bounds.removeFromTop(getRowHeight(*row, bounds.getWidth())));
            bounds.removeFromTop(getUiGap(*this));
        }
    }

private:
    static int getRowHeight(const juce::Component& row, int width)
    {
        if (const auto* text = dynamic_cast<const AboutTextRow*>(&row)) return text->getPreferredHeight(width);
        if (const auto* qr = dynamic_cast<const AboutQrRow*>(&row)) return qr->getPreferredHeight(width);
        return rowHeight;
    }

    std::unique_ptr<AboutQrRow> qrRow;
    std::vector<std::unique_ptr<AboutTextRow>> textRows;
    std::vector<std::unique_ptr<MarkdownLinkRow>> linkRows;
    std::vector<juce::Component*> contentRows;
};

class AboutPanel final : public juce::Component
{
public:
    explicit AboutPanel(juce::String text, std::function<void()> onBack)
        : document(std::move(text))
    {
        viewport.setName("about-viewport");
        viewport.setViewedComponent(&document, false);
        viewport.setScrollOnDragMode(juce::Viewport::ScrollOnDragMode::never);
        viewport.setWantsKeyboardFocus(false);
        addAndMakeVisible(viewport);
        scroll.setComponentID("about-vertical-scroll");
        scroll.getProperties().set("disableDockSelection", true);
        scroll.onValueChanged = [this]
        {
            viewport_scroll::scroll(viewport, scroll, viewport_scroll::Axis::vertical);
        };
        viewport_scroll::enableClickSteps(scroll, viewport, viewport_scroll::Axis::vertical);
        viewport.onViewChanged = [this]
        {
            viewport_scroll::sync(scroll, viewport, viewport_scroll::Axis::vertical);
        };
        addChildComponent(scroll);
        back.setComponentID("about-back");
        back.setBottomIndicatorsVisible(false, false);
        back.getProperties().set("disableDockSelection", true);
        back.getProperties().set("unitPageBack", true);
        back.getProperties().set("controlHelp", "Goes back to the main page");
        back.onTrigger = std::move(onBack);
        addAndMakeVisible(back);
    }
    ~AboutPanel() override { viewport.setViewedComponent(nullptr, false); }
    void resized() override
    {
        const auto gap = getUiGap(*this);
        const auto side = getSquareControlSize(*this);
        const auto bounds = getLocalBounds();
        back.setBounds(bounds.getX(), bounds.getY(),
                       juce::jmin(side, bounds.getWidth()), juce::jmin(side, bounds.getHeight()));
        // ABOUT content starts at the top and stays centred on the page: the
        // VSCR column on the right is mirrored by an equal one under BACK.
        auto viewportBounds = bounds;
        viewportBounds.removeFromLeft(gap);
        viewportBounds.removeFromRight(gap);
        document.fitQr(juce::jmax(1, viewportBounds.getWidth()), viewportBounds.getHeight());
        const bool overflow = document.getPreferredHeight(juce::jmax(1, viewportBounds.getWidth())) > viewportBounds.getHeight();
        scroll.setVisible(overflow);
        if (overflow)
        {
            scroll.setBounds(viewportBounds.removeFromRight(side).withHeight(juce::jmin(side, bounds.getHeight())));
            viewportBounds.removeFromRight(gap);
            viewportBounds.removeFromLeft(side + gap);
        }
        viewport.setBounds(viewportBounds);
        const auto width = juce::jmax(1, viewportBounds.getWidth());
        document.setSize(width, juce::jmax(viewportBounds.getHeight(), document.getPreferredHeight(width)));
        viewport_scroll::sync(scroll, viewport, viewport_scroll::Axis::vertical);
    }
private:
    AboutDocument document;
    UiScrollViewport viewport;
    LocalContinuousControl scroll { "VSCR" };
    PushControl back { "BACK" };
};
}

std::unique_ptr<juce::Component> makeAboutPanel(juce::String markdownText,
                                                std::function<void()> onBack)
{
    return std::make_unique<AboutPanel>(std::move(markdownText), std::move(onBack));
}
