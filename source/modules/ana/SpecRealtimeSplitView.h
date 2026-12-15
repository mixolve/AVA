#pragma once
#include "Processor.h"
#include "SpecMonitorMode.h"

namespace ana::spec::realtime_detail
{
inline bool shouldUseSplitView(const AnaModuleProcessor& processor,
                        const ana::spec::MonitorMode mode,
                        const bool mapMode) noexcept
{
    if (! ana::spec::supportsSplitView(mode))
        return false;

    if (mapMode)
        return true;

    const auto* split = processor.getRawParameterValue(
        AnaModuleProcessor::specSplitViewParameterId);
    return split != nullptr && split->load(std::memory_order_relaxed) >= 0.5f;
}
}
