#pragma once

#include "ModuleCopyTargets.h"

// ANA originals have independent APVTS instances in each crossover band.
// Copies already have a unique, persisted module-copy UID.
namespace ava::ana_host_slot_targets
{
inline constexpr auto prefix = "ana-band-";

inline juce::String makeOriginal(size_t band, const juce::String& parameterId)
{
    return juce::String(prefix) + juce::String(int(band) + 1) + ":" + parameterId;
}

inline juce::String make(size_t band, int uid, const juce::String& parameterId)
{
    return uid >= ava::module_stack::originalCount
        ? ava::module_copy_targets::make(uid, parameterId) : makeOriginal(band, parameterId);
}

inline bool parseOriginal(const juce::String& id, size_t& band, juce::String& parameterId)
{
    if (!id.startsWith(prefix)) return false;
    const auto start = int(juce::String(prefix).length());
    const auto separator = id.indexOfChar(':');
    if (separator <= start) return false;
    const auto digits = id.substring(start, separator);
    if (digits.length() > 2 || !digits.containsOnly("0123456789")) return false;
    const int number = digits.getIntValue();
    const auto local = id.substring(separator + 1);
    if (number < 1 || local.isEmpty() || makeOriginal(size_t(number - 1), local) != id) return false;
    band = size_t(number - 1);
    parameterId = local;
    return true;
}
}
