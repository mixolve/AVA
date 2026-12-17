#pragma once

#include "ModuleOrder.h"
#include "UiSvg.h"
#include <optional>

namespace module_colours
{
inline const juce::Identifier stateKey { "ava.editor.ui.module_colours" };
inline constexpr size_t cycleSize = 6;

enum class Group { unit, instance, modules, count };
// Retain the retired fourth colour token solely for old project compatibility.
inline constexpr size_t storedGroupCount = size_t(Group::count) + 1;
inline constexpr std::array<const char*, size_t(Group::count) + 1> groupLabels {
    "UNIT", "INST&X", "MODULES", "TO-DOCK"
};
inline constexpr juce::uint32 defaultDockColour = 0xffffffffu;
inline constexpr size_t dockColourIndex = size_t(Group::count);

inline juce::uint32 defaultGroupColour(size_t index)
{
    using ava::ui_svg::Palette;
    constexpr std::array roles {Palette::unit, Palette::instance, Palette::modules, Palette::modact};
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
    std::array<juce::uint32, storedGroupCount> groups = []
    {
        std::array<juce::uint32, storedGroupCount> colours {};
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

inline juce::String encodeLegacy(const Settings& settings)
{
    juce::StringArray tokens { settings.cycleEnabled ? "1" : "0", juce::String(settings.cycleLength) };
    for (auto colour : settings.cycle) tokens.add(toHex(colour));
    for (auto colour : settings.overrides) tokens.add(colour == 0 ? juce::String("AUTO") : toHex(colour));
    for (auto colour : settings.groups) tokens.add(toHex(colour));
    return tokens.joinIntoString("|");
}

inline juce::String encode(const Settings& settings)
{
    return encodeLegacy(settings) + "|" + toHex(settings.dockColour);
}

inline std::optional<Settings> decode(const juce::var& value)
{
    Settings settings;
    constexpr auto baseTokenCount = 2 + cycleSize + module_order::descriptions.size();
    constexpr auto tokenCount = baseTokenCount + storedGroupCount;
    if (!value.isString()) return std::nullopt;
    auto encoded = value.toString();
    if (encoded.length() > int((tokenCount + 1) * 7)) return std::nullopt;
    auto tokens = juce::StringArray::fromTokens(encoded, "|", "");
    if (tokens.size() == int(tokenCount + 1))
    {
        const auto last = tokens[tokens.size() - 1];
        const auto parsed = parseHex(last);
        if (!parsed || last != toHex(*parsed)) return std::nullopt;
        settings.dockColour = *parsed;
        tokens.remove(tokens.size() - 1);
        encoded = tokens.joinIntoString("|");
    }
    const int baseSize = int(baseTokenCount);
    const int totalSize = int(tokenCount);
    if (tokens.size() >= baseSize - 2 && tokens.size() < baseSize)
    {
        while (tokens.size() < baseSize) tokens.add("AUTO");
        encoded = tokens.joinIntoString("|");
    }
    else if (tokens.size() >= totalSize - 2 && tokens.size() < totalSize)
    {
        while (tokens.size() < totalSize)
            tokens.insert(tokens.size() - int(storedGroupCount), "AUTO");
        encoded = tokens.joinIntoString("|");
    }
    const auto hasGroupColours = tokens.size() == int(tokenCount);
    if ((!hasGroupColours && tokens.size() != int(baseTokenCount)) || (tokens[0] != "0" && tokens[0] != "1"))
        return std::nullopt;

    settings.cycleEnabled = tokens[0] == "1";
    settings.cycleLength = tokens[1].getIntValue();
    if (settings.cycleLength < 1 || settings.cycleLength > int(settings.cycle.size()))
        return std::nullopt;

    int index = 2;
    for (auto& colour : settings.cycle)
    {
        const auto parsed = parseHex(tokens[index++]);
        if (!parsed) return std::nullopt;
        colour = *parsed;
    }
    for (auto& colour : settings.overrides)
    {
        const auto token = tokens[index++];
        if (token == "AUTO") continue;
        const auto parsed = parseHex(token);
        if (!parsed) return std::nullopt;
        colour = *parsed;
    }
    if (hasGroupColours)
        for (auto& colour : settings.groups)
        {
            const auto parsed = parseHex(tokens[index++]);
            if (!parsed) return std::nullopt;
            colour = *parsed;
        }
    const auto canonical = encodeLegacy(settings);
    if (!(hasGroupColours ? canonical == encoded : canonical.startsWith(encoded + "|"))) return std::nullopt;
    return settings;
}

inline Settings read(const juce::ValueTree& state)
{
    return decode(state.getProperty(stateKey)).value_or(Settings {});
}
}
