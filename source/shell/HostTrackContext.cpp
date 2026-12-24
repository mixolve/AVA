#include "HostTrackContext.h"
#include "../modules/shared/ChannelRouting.h"

#include <array>
#include <functional>
#include <limits>
#include <algorithm>
#include <utility>
#include <vector>

#if JucePlugin_Build_VST3
 #if defined(__clang__)
  #pragma clang diagnostic push
  #pragma clang diagnostic ignored "-Wshadow-field-in-constructor"
 #endif
 #include <pluginterfaces/base/funknown.h>
 #if defined(__clang__)
  #pragma clang diagnostic pop
 #endif

#endif

#if JucePlugin_Build_VST3
struct ReaProject;
struct MediaTrack;
struct MediaItem_Take;
#endif

namespace ava::host
{
struct ReaperHostContext
{
    std::function<void*(const char*)> getReaperApi;
    std::function<void*(int)> getReaperParent;
};

#if JucePlugin_Build_VST3
// Cockos VST3 host extension, queried from the host application for this FX.
class ReaperHostApplication : public Steinberg::FUnknown
{
public:
    virtual void* PLUGIN_API getReaperApi(const char* functionName) = 0;
    virtual void* PLUGIN_API getReaperParent(Steinberg::uint32 which) = 0;
    virtual void* PLUGIN_API reaperExtended(Steinberg::uint32, void*, void*, void*) = 0;
};

static constexpr Steinberg::TUID reaperHostId = INLINE_UID(
    0x79655E36, 0x77EE4267, 0xA573FEF7, 0x4912C27C);
#endif

#if JucePlugin_Build_VST3
template <typename Function>
static Function api(const ReaperHostContext& host, const char* name)
{
    return reinterpret_cast<Function>(host.getReaperApi(name));
}

static juce::String trackName(const ReaperHostContext& host, MediaTrack* track)
{
    if (track == nullptr) return {};
    if (const auto getName = api<bool (*)(MediaTrack*, char*, int)>(host, "GetTrackName"))
    {
        std::array<char, 4096> name {};
        if (getName(track, name.data(), int(name.size())))
        {
            name.back() = '\0';
            return juce::String::fromUTF8(name.data());
        }
    }
    return {};
}

static int trackNumber(const ReaperHostContext& host, MediaTrack* track)
{
    if (track == nullptr) return -1;
    if (const auto read = api<double (*)(MediaTrack*, const char*)>(host, "GetMediaTrackInfo_Value"))
    {
        const auto number = read(track, "IP_TRACKNUMBER");
        if (juce::exactlyEqual(number, -1.0)) return 0; // Master track (including monitoring FX)
        if (number >= 1.0 && number <= double(std::numeric_limits<int>::max())) return int(number);
    }
    return -1;
}

static juce::String guidString(const void* guid)
{
    // REAPER GUIDs are 16 bytes. Their byte spelling is stable across
    // renames and reordering, and never depends on a project-local index.
    return guid != nullptr ? juce::String::toHexString(guid, 16, 0).toLowerCase() : juce::String();
}

static constexpr int recordFxOffset = 0x1000000;

// The FX of one track or take: indexes, IDs, names and containers.
struct FxChain
{
    FxChain(const ReaperHostContext& host, MediaTrack* trackIn, MediaItem_Take* takeIn)
        : track(trackIn), take(takeIn)
    {
        if (take != nullptr)
        {
            takeCount = api<int (*)(MediaItem_Take*)>(host, "TakeFX_GetCount");
            takeGuid = api<const void* (*)(MediaItem_Take*, int)>(host, "TakeFX_GetFXGUID");
            takeConfig = api<bool (*)(MediaItem_Take*, int, const char*, char*, int)>(host, "TakeFX_GetNamedConfigParm");
        }
        else if (track != nullptr)
        {
            trackCount = api<int (*)(MediaTrack*)>(host, "TrackFX_GetCount");
            recordCount = api<int (*)(MediaTrack*)>(host, "TrackFX_GetRecCount");
            trackGuid = api<const void* (*)(MediaTrack*, int)>(host, "TrackFX_GetFXGUID");
            trackConfig = api<bool (*)(MediaTrack*, int, const char*, char*, int)>(host, "TrackFX_GetNamedConfigParm");
        }
    }

    int mainCount() const { return takeCount ? takeCount(take) : trackCount ? trackCount(track) : 0; }
    int inputCount() const { return recordCount ? recordCount(track) : 0; }

    juce::String guid(int fx) const
    {
        return guidString(takeGuid ? takeGuid(take, fx) : trackGuid ? trackGuid(track, fx) : nullptr);
    }

    std::optional<juce::String> config(int fx, const char* key) const
    {
        std::array<char, 256> text {};
        const auto size = int(text.size()) - 1;
        if (!(takeConfig ? takeConfig(take, fx, key, text.data(), size)
                         : trackConfig && trackConfig(track, fx, key, text.data(), size))) return std::nullopt;
        return juce::String::fromUTF8(text.data()).trim();
    }

    // Visits every FX, those inside containers too, until the visitor returns
    // true. The slot counts from 1 in the FX chain or in the container.
    void visit(bool mainFx, const std::function<bool(int fx, int slot)>& visitor) const
    {
        struct Item { int fx, slot; };
        std::vector<Item> pending;
        for (int index = 0, count = mainFx ? mainCount() : 0; index < count; ++index)
            pending.push_back({ index, index + 1 });
        for (int index = 0, count = inputCount(); index < count; ++index)
            pending.push_back({ recordFxOffset | index, index + 1 });
        for (size_t cursor = 0; cursor < pending.size() && cursor < maximumFx; ++cursor)
        {
            const auto item = pending[cursor];
            if (visitor(item.fx, item.slot)) return;
            const auto count = config(item.fx, "container_count");
            if (!count) continue;
            for (int child = 0; child < count->getIntValue() && pending.size() < maximumFx; ++child)
                if (const auto address = config(item.fx, ("container_item." + juce::String(child)).toRawUTF8()))
                    pending.push_back({ address->getIntValue(), child + 1 });
        }
    }

private:
    static constexpr size_t maximumFx = 4096;
    MediaTrack* track;
    MediaItem_Take* take;
    int (*takeCount)(MediaItem_Take*) = nullptr;
    int (*trackCount)(MediaTrack*) = nullptr;
    int (*recordCount)(MediaTrack*) = nullptr;
    const void* (*takeGuid)(MediaItem_Take*, int) = nullptr;
    const void* (*trackGuid)(MediaTrack*, int) = nullptr;
    bool (*takeConfig)(MediaItem_Take*, int, const char*, char*, int) = nullptr;
    bool (*trackConfig)(MediaTrack*, int, const char*, char*, int) = nullptr;
};

struct FxContext
{
    ReaProject* project = nullptr;
    MediaTrack* track = nullptr;
    MediaItem_Take* take = nullptr;
    int index = -1;
    int trackUnitOrdinal = 0;
    bool monitoring = false;
    juce::String guid;
};

static FxContext findFx(const ReaperHostContext& host)
{
    FxContext context;
    context.project = static_cast<ReaProject*>(host.getReaperParent(3));
    context.take = static_cast<MediaItem_Take*>(host.getReaperParent(2));
    context.track = static_cast<MediaTrack*>(host.getReaperParent(1));
    if (context.take != nullptr && context.track == nullptr)
        if (const auto getTrack = api<MediaTrack* (*)(MediaItem_Take*)>(host, "GetMediaItemTake_Track"))
            context.track = getTrack(context.take);

    const auto chainPosition = reinterpret_cast<intptr_t>(host.getReaperParent(6));
    constexpr int firstPosition = 1;
    const auto reportedIndex = chainPosition >= firstPosition && chainPosition <= std::numeric_limits<int>::max()
        ? int(chainPosition) - firstPosition : -1;
    if (context.take == nullptr && reportedIndex >= 0 && (reportedIndex & recordFxOffset) != 0)
    {
        // REAPER addresses hardware-output FX through the master record-FX
        // API. The plug-in context can omit the parent MediaTrack.
        const auto getMaster = api<MediaTrack* (*)(ReaProject*)>(host, "GetMasterTrack");
        auto* master = getMaster ? getMaster(context.project) : nullptr;
        context.monitoring = context.track == nullptr || (master != nullptr && context.track == master);
        if (context.monitoring) context.track = master;
    }
    if (context.track == nullptr) return context;
    const FxChain chain(host, context.track, context.take);
    const auto isAva = [&](int fx)
    {
        const auto name = chain.config(fx, "fx_name").value_or(juce::String());
        const auto baseName = name.startsWithIgnoreCase("VST3: ") ? name.substring(6) : name;
        return baseName.equalsIgnoreCase("AVA") || baseName.equalsIgnoreCase("AVA (mixolve)");
    };
    const auto matchesCurrentFormat = [&](int fx)
    {
        if (!isAva(fx)) return false;
        const auto type = chain.config(fx, "fx_type");
        return !type || type->startsWithIgnoreCase("VST3");
    };
    if (reportedIndex >= 0 && matchesCurrentFormat(reportedIndex))
    {
        context.index = reportedIndex;
    }
    else
    {
        // If the host cannot supply the position, only address an unambiguous
        // AVA. Include input FX and container children when checking uniqueness.
        chain.visit(!context.monitoring, [&](int fx, int)
        {
            if (!matchesCurrentFormat(fx)) return false;
            const bool unambiguous = context.index < 0;
            context.index = unambiguous ? fx : -1;
            return !unambiguous;
        });
    }
    if (context.index >= 0) context.guid = chain.guid(context.index);
    if (context.take == nullptr && juce::isPositiveAndBelow(context.index, 2 * recordFxOffset))
    {
        const auto offset = context.index & recordFxOffset;
        int units = 0, ordinal = 0;
        for (int index = 0, count = offset == 0 ? chain.mainCount() : chain.inputCount(); index < count; ++index)
            if (isAva(offset | index))
            {
                ++units;
                if ((offset | index) == context.index) ordinal = units;
            }
        if (units > 1) context.trackUnitOrdinal = ordinal;
    }
    return context;
}

static int fxChainPosition(const ReaperHostContext& host, const FxContext& fx)
{
    if (fx.index < 0) return -1;
    // REAPER encodes input/monitor FX with a high bit; it is not part of
    // the displayed slot number. Ordinary chains are zero-based internally.
    if (fx.index < 2 * recordFxOffset) return (fx.index & ~recordFxOffset) + 1;

    // Container addresses are encoded, not linear slot numbers. Find the
    // immediate parent's child slot using the same API as FX discovery.
    int position = -1;
    FxChain(host, fx.track, fx.take).visit(true, [&](int index, int slot)
    {
        if (index != fx.index) return false;
        position = slot;
        return true;
    });
    return position;
}

static FxStatus readFxStatus(const ReaperHostContext& host, const FxContext& fx)
{
    FxStatus result;
    if (fx.index < 0 || fx.guid.isEmpty()) return result;
    if (fx.take != nullptr)
    {
        if (const auto read = api<bool (*)(MediaItem_Take*, int)>(host, "TakeFX_GetEnabled"))
            result.bypass = read(fx.take, fx.index) ? 0 : 1;
        if (const auto read = api<bool (*)(MediaItem_Take*, int)>(host, "TakeFX_GetOffline"))
            result.offline = read(fx.take, fx.index) ? 1 : 0;
        result.canSetBypass = api<void (*)(MediaItem_Take*, int, bool)>(host, "TakeFX_SetEnabled") != nullptr;
    }
    else if (fx.track != nullptr)
    {
        if (const auto read = api<bool (*)(MediaTrack*, int)>(host, "TrackFX_GetEnabled"))
            result.bypass = read(fx.track, fx.index) ? 0 : 1;
        if (const auto read = api<bool (*)(MediaTrack*, int)>(host, "TrackFX_GetOffline"))
            result.offline = read(fx.track, fx.index) ? 1 : 0;
        result.canSetBypass = api<void (*)(MediaTrack*, int, bool)>(host, "TrackFX_SetEnabled") != nullptr;
    }
    return result;
}

static FxContext resolveFx(const ReaperHostContext& host, const FxLocation& location)
{
    FxContext fx;
    if (location.project == 0 || location.fxGuid.isEmpty()
        || reinterpret_cast<uintptr_t>(host.getReaperParent(3)) != location.project) return fx;
    fx.project = reinterpret_cast<ReaProject*>(location.project);
    const auto validate = api<bool (*)(ReaProject*, void*, const char*)>(host, "ValidatePtr2");
    if (validate == nullptr) return {};
    if (location.take != 0)
    {
        fx.take = reinterpret_cast<MediaItem_Take*>(location.take);
        if (!validate(fx.project, fx.take, "MediaItem_Take*")) return {};
        if (const auto getTrack = api<MediaTrack* (*)(MediaItem_Take*)>(host, "GetMediaItemTake_Track"))
            fx.track = getTrack(fx.take);
    }
    else
    {
        fx.track = reinterpret_cast<MediaTrack*>(location.track);
        if (fx.track == nullptr || !validate(fx.project, fx.track, "MediaTrack*")) return {};
    }
    const FxChain chain(host, fx.track, fx.take);
    const auto matches = [&](int index) { return index >= 0 && chain.guid(index) == location.fxGuid; };
    if (matches(location.index)) fx.index = location.index;
    else
        chain.visit(true, [&](int index, int)
        {
            if (!matches(index)) return false;
            fx.index = index;
            return true;
        });
    if (fx.index >= 0) fx.guid = location.fxGuid;
    return fx;
}

static juce::String numberTrackName(juce::String name, const FxContext& fx)
{
    if (fx.trackUnitOrdinal > 0 && name.isNotEmpty())
        name << " " << juce::String(fx.trackUnitOrdinal).paddedLeft('0', 2);
    return name;
}

using ChannelMask = uint64_t;

struct Receive
{
    MediaTrack* source = nullptr;
    ChannelMask channels = 0;
};

struct RoutingApi
{
    explicit RoutingApi(const ReaperHostContext& host)
        : sendCount(api<int (*)(MediaTrack*, int)>(host, "GetTrackNumSends")),
          getSend(api<void* (*)(MediaTrack*, int, int, const char*, void*)>(host, "GetSetTrackSendInfo")),
          getSendValue(api<double (*)(MediaTrack*, int, int, const char*)>(host, "GetTrackSendInfo_Value")),
          getPins(api<int (*)(MediaTrack*, int, int, int, int*)>(host, "TrackFX_GetPinMappings")) {}

    bool canRead() const { return sendCount && getSend && getSendValue && getPins; }

    std::vector<Receive> receives(MediaTrack* track) const
    {
        std::vector<Receive> result;
        for (int index = 0, count = sendCount(track, -1); index < count; ++index)
        {
            const auto sourceChannel = int(getSendValue(track, -1, index, "I_SRCCHAN"));
            if (sourceChannel < 0) continue;
            const auto destination = int(getSendValue(track, -1, index, "I_DSTCHAN"));
            const auto start = destination & 1023;
            if (start >= 64) continue;
            const auto sourceWidth = sourceChannel >> 10;
            const auto width = std::min(64 - start, (destination & 1024) || sourceWidth == 1 ? 1
                                                    : std::max(2, sourceWidth * 2));
            const auto mask = width == 64 ? ~ChannelMask(0) : ((ChannelMask(1) << width) - 1) << start;
            result.push_back({static_cast<MediaTrack*>(getSend(track, -1, index, "P_SRCTRACK", nullptr)), mask});
        }
        return result;
    }

    ChannelMask pin(const FxContext& fx, int index) const
    {
        int high = 0;
        const auto low = getPins(fx.track, fx.index, 0, index, &high);
        return ChannelMask(uint32_t(low)) | (ChannelMask(uint32_t(high)) << 32);
    }

    int (*sendCount)(MediaTrack*, int);
    void* (*getSend)(MediaTrack*, int, int, const char*, void*);
    double (*getSendValue)(MediaTrack*, int, int, const char*);
    int (*getPins)(MediaTrack*, int, int, int, int*);
};

static bool isTrackFx(const FxContext& fx)
{
    return fx.project != nullptr && fx.track != nullptr && fx.take == nullptr && !fx.monitoring
        && juce::isPositiveAndBelow(fx.index, recordFxOffset) && fx.guid.isNotEmpty();
}

static ChannelMask choiceMask(const RoutingApi& routing, const FxContext& fx, int choice)
{
    const auto [left, right] = ava::channels::decode(choice);
    return routing.pin(fx, left) | (right >= 0 ? routing.pin(fx, right) : 0);
}

#endif

void TrackContext::setIHostApplication(Steinberg::FUnknown* application)
{
#if JucePlugin_Build_VST3
    std::shared_ptr<const ReaperHostContext> next;
    void* queried = nullptr;
    if (application != nullptr && application->queryInterface(reaperHostId, &queried) == Steinberg::kResultOk
        && queried != nullptr)
    {
        const auto host = std::shared_ptr<ReaperHostApplication>(
            static_cast<ReaperHostApplication*>(queried), [](auto* ref) { ref->release(); });
        next = std::make_shared<ReaperHostContext>(ReaperHostContext{
            [host](const char* name) { return host->getReaperApi(name); },
            [host](int which) { return host->getReaperParent(Steinberg::uint32(which)); }
        });
    }

    const juce::ScopedLock guard(contextLock);
    reaperHost.swap(next);
#else
    juce::ignoreUnused(application);
#endif
}

void TrackContext::setTrackName(juce::String name)
{
    const juce::ScopedLock guard(contextLock);
    trackName = std::move(name);
}

std::shared_ptr<const ReaperHostContext> TrackContext::getReaperHost() const
{
    const auto* messageManager = juce::MessageManager::getInstanceWithoutCreating();
    if (messageManager == nullptr || !messageManager->isThisTheMessageThread()) return {};
    const juce::ScopedLock guard(contextLock);
    return reaperHost;
}

void* TrackContext::getReaperApi(const char* name) const
{
    if (const auto host = getReaperHost()) return host->getReaperApi(name);
    return nullptr;
}

FxLocation TrackContext::getFxLocation() const
{
    FxLocation result;
#if JucePlugin_Build_VST3
    if (const auto host = getReaperHost())
    {
        const auto fx = findFx(*host);
        result.project = reinterpret_cast<uintptr_t>(fx.project);
        result.fxGuid = fx.guid;
        result.track = reinterpret_cast<uintptr_t>(fx.track);
        result.take = reinterpret_cast<uintptr_t>(fx.take);
        result.index = fx.index;
        result.status = readFxStatus(*host, fx);
        result.trackNumber = trackNumber(*host, fx.track);
        result.chainPosition = fxChainPosition(*host, fx);
        result.trackName = numberTrackName(fx.monitoring ? juce::String("Hardware Output") : ava::host::trackName(*host, fx.track), fx);
    }
#endif
    if (result.trackName.isEmpty())
    {
        const juce::ScopedLock guard(contextLock);
        result.trackName = trackName;
    }
    return result;
}

FxStatus TrackContext::getFxStatus(const FxLocation& location, int* number, int* chainPosition) const
{
#if JucePlugin_Build_VST3
    if (const auto host = getReaperHost())
    {
        const auto fx = resolveFx(*host, location);
        if (number != nullptr && fx.index >= 0)
            *number = trackNumber(*host, fx.track);
        if (chainPosition != nullptr && fx.index >= 0)
            *chainPosition = fxChainPosition(*host, fx);
        return readFxStatus(*host, fx);
    }
#else
    juce::ignoreUnused(location, number, chainPosition);
#endif
    return {};
}

void TrackContext::setFxBypass(const FxLocation& location, bool bypass) const
{
#if JucePlugin_Build_VST3
    if (const auto host = getReaperHost())
    {
        const auto fx = resolveFx(*host, location);
        const auto status = readFxStatus(*host, fx);
        if (status.offline != 0 || status.bypass < 0 || !status.canSetBypass) return;
        if (fx.take != nullptr)
        {
            if (const auto write = api<void (*)(MediaItem_Take*, int, bool)>(*host, "TakeFX_SetEnabled"))
                write(fx.take, fx.index, !bypass);
        }
        else if (fx.track != nullptr)
            if (const auto write = api<void (*)(MediaTrack*, int, bool)>(*host, "TrackFX_SetEnabled"))
                write(fx.track, fx.index, !bypass);
    }
#else
    juce::ignoreUnused(location, bypass);
#endif
}

juce::StringArray TrackContext::getSidechainLabels() const
{
    auto labels = ava::channels::choices();
#if JucePlugin_Build_VST3
    const auto host = getReaperHost();
    if (!host) return labels;
    const auto fx = findFx(*host);
    const RoutingApi routing(*host);
    const bool hasTrackRouting = isTrackFx(fx) && routing.canRead();
    const auto received = hasTrackRouting ? routing.receives(fx.track) : std::vector<Receive>();
    const auto sourceName = [&](MediaTrack* track)
    {
        return ava::host::trackName(*host, track).replaceCharacters("\r\n", "  ").trim().toUpperCase();
    };
    const auto ownTrack = numberTrackName(fx.monitoring ? juce::String("HARDWARE OUTPUT") : sourceName(fx.track), fx);
    for (int choice = 0; choice < labels.size(); ++choice)
    {
        const auto channels = hasTrackRouting ? choiceMask(routing, fx, choice) : ChannelMask(0);
        juce::StringArray names;
        for (const auto& receive : received)
            if ((receive.channels & channels) != 0)
                if (const auto name = sourceName(receive.source); name.isNotEmpty())
                    names.addIfNotAlreadyThere(name);

        const bool mainInput = ava::channels::decode(choice)[0] < 2;
        if (names.isEmpty() && ownTrack.isNotEmpty() && (mainInput || (channels & 3) != 0))
            names.add(ownTrack);
        if (!names.isEmpty()) labels.set(choice, labels[choice] + "\n" + names.joinIntoString(" + "));
    }
#endif
    return labels;
}
}
