#pragma once

#include "ModuleOrder.h"
#include "UiSvg.h"
#include <optional>

namespace module_colours
{
inline const juce::Identifier stateKey { "ava.editor.ui.module_colours" };
inline constexpr size_t cycleSize = 6;
inline constexpr int cycleMinLength = 2;

enum class Group { unit, instance, count };
inline constexpr std::array<const char*, size_t(Group::count) + 1> groupLabels {
    "UNIT", "INST&X", "TO-DOCK"
};
inline constexpr juce::uint32 defaultDockColour = 0xffffffffu;
inline constexpr size_t dockColourIndex = size_t(Group::count);

inline juce::uint32 defaultGroupColour(size_t index)
{
    using ava::ui_svg::Palette;
    constexpr std::array roles {Palette::unit, Palette::instance};
    return ava::ui_svg::paletteColour(roles[index]).getARGB();
}

inline juce::uint32 defaultCycleColour(size_t index)
{
    using ava::ui_svg::Palette;
    constexpr std::array roles {
        Palette::cycle1, Palette::cycle2, Palette::cycle3, Palette::cycle4, Palette::cycle5, Palette::cycle6
    };
    return ava::ui_svg::paletteColour(roles[index]).getARGB();
}

struct Settings
{
    std::array<juce::uint32, size_t(Group::count)> groups = []
    {
        std::array<juce::uint32, size_t(Group::count)> colours {};
        for (size_t i = 0; i < colours.size(); ++i) colours[i] = defaultGroupColour(i);
        return colours;
    }();

    juce::uint32 dockColour = defaultDockColour;

    juce::Colour groupAccent(Group group) const { return juce::Colour(groups[size_t(group)]); }

    bool cycleEnabled = true;
    int cycleLength = int(cycleSize);
    std::array<juce::uint32, cycleSize> cycle = []
    {
        std::array<juce::uint32, cycleSize> colours {};
        for (size_t i = 0; i < colours.size(); ++i) colours[i] = defaultCycleColour(i);
        return colours;
    }();
    std::array<juce::uint32, module_order::descriptions.size()> overrides {};

    juce::Colour accent(int type, size_t chainPosition) const
    {
        if (type >= 0 && size_t(type) < overrides.size() && overrides[size_t(type)] != 0)
            return juce::Colour(overrides[size_t(type)]);

        return cycleEnabled ? juce::Colour(cycle[chainPosition % size_t(cycleLength)])
                            : juce::Colours::transparentBlack;
    }
};

inline juce::String toHex(juce::uint32 colour)
{
    return juce::String::toHexString(int(colour & 0xffffff)).paddedLeft('0', 6).toUpperCase();
}

inline std::optional<juce::uint32> parseHex(juce::String text)
{
    text = text.trim();
    if (text.startsWithChar('#')) text = text.substring(1);
    if (text.length() != 6 || !text.containsOnly("0123456789abcdefABCDEF"))
        return std::nullopt;

    return 0xff000000u | juce::uint32(text.getHexValue32());
}

inline juce::String encode(const Settings& settings)
{
    juce::StringArray tokens { settings.cycleEnabled ? "1" : "0", juce::String(settings.cycleLength) };
    for (auto colour : settings.cycle) tokens.add(toHex(colour));
    for (auto colour : settings.overrides) tokens.add(colour == 0 ? juce::String("AUTO") : toHex(colour));
    for (auto colour : settings.groups) tokens.add(toHex(colour));
    tokens.add(toHex(settings.dockColour));
    return tokens.joinIntoString("|");
}

inline std::optional<Settings> decode(const juce::var& value)
{
    if (!value.isString()) return std::nullopt;
    const auto tokens = juce::StringArray::fromTokens(value.toString(), "|", "");
    Settings settings;
    int index = 0;
    const auto next = [&]() { return index < tokens.size() ? tokens[index++] : juce::String(); };
    const auto enabled = next();
    if (enabled == "0" || enabled == "1") settings.cycleEnabled = enabled == "1";
    const auto length = next().getIntValue();
    if (length >= cycleMinLength && length <= int(settings.cycle.size())) settings.cycleLength = length;
    const auto readColour = [&](juce::uint32& colour)
    {
        if (const auto parsed = parseHex(next())) colour = *parsed;
    };
    for (auto& colour : settings.cycle) readColour(colour);
    for (auto& colour : settings.overrides) readColour(colour);
    for (auto& colour : settings.groups) readColour(colour);
    readColour(settings.dockColour);
    return settings;
}

inline Settings read(const juce::ValueTree& state)
{
    return decode(state.getProperty(stateKey)).value_or(Settings {});
}
}
