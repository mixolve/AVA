#pragma once

#include "ModuleOrder.h"
#include <optional>

namespace module_colours
{
inline const juce::Identifier stateKey { "ava.editor.ui.module_colours" };
inline constexpr std::array<juce::uint32, 6> defaultCycle {
    0xffffcc99, 0xffffff99, 0xffccff99, 0xff99ffcc, 0xff9999ff, 0xffff99cc
};

enum class Group { unit, instance, modules, modact, count };
struct GroupDescription
{
    const char* label;
    juce::uint32 defaultColour;
};
inline constexpr std::array<GroupDescription, size_t(Group::count)> groupDescriptions {{
    { "UNIT", 0xffff9999 }, { "INSTANCE", 0xff99ccff },
    { "MODULES", 0xffcc99ff }, { "MODULES ACTIVE", 0xffcc99ff }
}};

struct Settings
{
    std::array<juce::uint32, groupDescriptions.size()> groups = []
    {
        std::array<juce::uint32, groupDescriptions.size()> colours {};
        for (size_t i = 0; i < colours.size(); ++i) colours[i] = groupDescriptions[i].defaultColour;
        return colours;
    }();

    juce::Colour groupAccent(Group group) const { return juce::Colour(groups[size_t(group)]); }

    bool cycleEnabled = true;
    int cycleLength = int(defaultCycle.size());
    std::array<juce::uint32, defaultCycle.size()> cycle = defaultCycle;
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
    return tokens.joinIntoString("|");
}

inline std::optional<Settings> decode(const juce::var& value)
{
    Settings settings;
    constexpr auto baseTokenCount = 2 + defaultCycle.size() + module_order::descriptions.size();
    constexpr auto tokenCount = baseTokenCount + groupDescriptions.size();
    if (!value.isString()) return std::nullopt;
    auto encoded = value.toString();
    if (encoded.length() > int(tokenCount * 7)) return std::nullopt;
    auto tokens = juce::StringArray::fromTokens(encoded, "|", "");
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
            tokens.insert(tokens.size() - int(groupDescriptions.size()), "AUTO");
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
    const auto canonical = encode(settings);
    if (!(hasGroupColours ? canonical == encoded : canonical.startsWith(encoded + "|"))) return std::nullopt;
    return settings;
}

inline Settings read(const juce::ValueTree& state)
{
    return decode(state.getProperty(stateKey)).value_or(Settings {});
}
}
