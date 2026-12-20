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
    const auto trackGuid = api<const void* (*)(MediaTrack*, int)>(host, "TrackFX_GetFXGUID");
    const auto takeGuid = api<const void* (*)(MediaItem_Take*, int)>(host, "TakeFX_GetFXGUID");
    const auto trackConfig = api<bool (*)(MediaTrack*, int, const char*, char*, int)>(host, "TrackFX_GetNamedConfigParm");
    const auto takeConfig = api<bool (*)(MediaItem_Take*, int, const char*, char*, int)>(host, "TakeFX_GetNamedConfigParm");
    const auto readConfig = [&](int fx, const char* key, char* out, int length)
    {
        return context.take != nullptr
            ? takeConfig && takeConfig(context.take, fx, key, out, length)
            : trackConfig && trackConfig(context.track, fx, key, out, length);
    };
    const auto isAva = [&](int fx)
    {
        std::array<char, 256> buff {};
        if (!readConfig(fx, "fx_name", buff.data(), int(buff.size()))) return false;
        buff.back() = '\0';
        const auto name = juce::String::fromUTF8(buff.data()).trim();
        const auto baseName = name.startsWithIgnoreCase("VST3: ")
            ? name.substring(6) : name;
        return baseName.equalsIgnoreCase("AVA") || baseName.equalsIgnoreCase("AVA (mixolve)");
    };
    const auto matchesCurrentFormat = [&](int fx)
    {
        if (!isAva(fx)) return false;
        std::array<char, 32> type {};
        if (!readConfig(fx, "fx_type", type.data(), int(type.size()))) return true;
        const auto name = juce::String::fromUTF8(type.data(), int(type.size()));
        return name.startsWithIgnoreCase("VST3");
    };
    const auto trackCount = api<int (*)(MediaTrack*)>(host, "TrackFX_GetCount");
    const auto recordCount = api<int (*)(MediaTrack*)>(host, "TrackFX_GetRecCount");
    if (reportedIndex >= 0 && matchesCurrentFormat(reportedIndex))
    {
        context.index = reportedIndex;
    }
    else
    {
        // If the host cannot supply the position, only address an unambiguous
        // AVA. Include input FX and container children when checking uniqueness.
        const auto takeCount = api<int (*)(MediaItem_Take*)>(host, "TakeFX_GetCount");
        int count = context.take != nullptr ? (takeCount ? takeCount(context.take) : 0)
                                            : (trackCount ? trackCount(context.track) : 0);
        std::vector<int> pending;
        if (!context.monitoring)
            for (int index = 0; index < count; ++index) pending.push_back(index);
        if (context.take == nullptr && recordCount != nullptr)
            for (int index = 0; index < recordCount(context.track); ++index)
                pending.push_back(recordFxOffset | index);
        for (size_t cursor = 0; cursor < pending.size() && cursor < 4096; ++cursor)
        {
            const auto fx = pending[cursor];
            if (matchesCurrentFormat(fx))
            {
                if (context.index >= 0) { context.index = -1; break; }
                context.index = fx;
            }
            std::array<char, 32> text {};
            if (readConfig(fx, "container_count", text.data(), int(text.size())))
                for (int child = 0; child < juce::String(text.data()).getIntValue() && child < 4096; ++child)
                {
                    const auto key = "container_item." + juce::String(child);
                    std::array<char, 32> address {};
                    if (readConfig(fx, key.toRawUTF8(), address.data(), int(address.size())))
                        pending.push_back(juce::String(address.data()).getIntValue());
                }
        }
    }
    if (context.index >= 0)
        context.guid = guidString(context.take != nullptr
            ? (takeGuid ? takeGuid(context.take, context.index) : nullptr)
            : (trackGuid ? trackGuid(context.track, context.index) : nullptr));
    if (context.take == nullptr && juce::isPositiveAndBelow(context.index, 2 * recordFxOffset))
    {
        const auto offset = context.index & recordFxOffset;
        const auto countFx = offset == 0 ? trackCount : recordCount;
        int units = 0, ordinal = 0;
        for (int index = 0, count = countFx ? countFx(context.track) : 0; index < count; ++index)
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
    const auto trackConfig = api<bool (*)(MediaTrack*, int, const char*, char*, int)>(host, "TrackFX_GetNamedConfigParm");
    const auto takeConfig = api<bool (*)(MediaItem_Take*, int, const char*, char*, int)>(host, "TakeFX_GetNamedConfigParm");
    const auto config = [&](int index, const char* key, char* text, int size)
    {
        return fx.take != nullptr ? takeConfig && takeConfig(fx.take, index, key, text, size)
                                  : trackConfig && fx.track != nullptr && trackConfig(fx.track, index, key, text, size);
    };
    std::vector<int> pending;
    if (fx.take != nullptr)
    {
        if (const auto count = api<int (*)(MediaItem_Take*)>(host, "TakeFX_GetCount"))
            for (int i = 0, n = count(fx.take); i < n; ++i) pending.push_back(i);
    }
    else if (fx.track != nullptr)
    {
        if (const auto count = api<int (*)(MediaTrack*)>(host, "TrackFX_GetCount"))
            for (int i = 0, n = count(fx.track); i < n; ++i) pending.push_back(i);
        if (const auto count = api<int (*)(MediaTrack*)>(host, "TrackFX_GetRecCount"))
            for (int i = 0, n = count(fx.track); i < n; ++i) pending.push_back(recordFxOffset | i);
    }
    for (size_t cursor = 0; cursor < pending.size() && cursor < 4096; ++cursor)
    {
        const auto index = pending[cursor];
        std::array<char, 32> text {};
        if (!config(index, "container_count", text.data(), int(text.size()))) continue;
        const auto count = juce::jlimit(0, 4096, juce::String(text.data()).getIntValue());
        for (int child = 0; child < count; ++child)
        {
            const auto key = "container_item." + juce::String(child);
            std::array<char, 32> address {};
            if (!config(index, key.toRawUTF8(), address.data(), int(address.size()))) continue;
            const auto childIndex = juce::String(address.data()).getIntValue();
            if (childIndex == fx.index) return child + 1;
            if (pending.size() < 4096 && childIndex >= 2 * recordFxOffset)
                pending.push_back(childIndex);
        }
    }
    return -1;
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
    const auto trackGuid = api<const void* (*)(MediaTrack*, int)>(host, "TrackFX_GetFXGUID");
    const auto takeGuid = api<const void* (*)(MediaItem_Take*, int)>(host, "TakeFX_GetFXGUID");
    const auto matches = [&](int index)
    {
        return index >= 0 && guidString(fx.take != nullptr
            ? (takeGuid ? takeGuid(fx.take, index) : nullptr)
            : (trackGuid ? trackGuid(fx.track, index) : nullptr)) == location.fxGuid;
    };
    if (matches(location.index)) fx.index = location.index;
    else
    {
        std::vector<int> pending;
        if (fx.take != nullptr)
        {
            if (const auto count = api<int (*)(MediaItem_Take*)>(host, "TakeFX_GetCount"))
                for (int i = 0, n = count(fx.take); i < n; ++i) pending.push_back(i);
        }
        else
        {
            if (const auto count = api<int (*)(MediaTrack*)>(host, "TrackFX_GetCount"))
                for (int i = 0, n = count(fx.track); i < n; ++i) pending.push_back(i);
            if (const auto count = api<int (*)(MediaTrack*)>(host, "TrackFX_GetRecCount"))
                for (int i = 0, n = count(fx.track); i < n; ++i) pending.push_back(recordFxOffset | i);
        }
        const auto trackConfig = api<bool (*)(MediaTrack*, int, const char*, char*, int)>(host, "TrackFX_GetNamedConfigParm");
        const auto takeConfig = api<bool (*)(MediaItem_Take*, int, const char*, char*, int)>(host, "TakeFX_GetNamedConfigParm");
        const auto config = [&](int index, const char* key, char* text, int size)
        {
            return fx.take != nullptr ? takeConfig && takeConfig(fx.take, index, key, text, size)
                                      : trackConfig && trackConfig(fx.track, index, key, text, size);
        };
        for (size_t cursor = 0; cursor < pending.size() && cursor < 4096; ++cursor)
        {
            const auto index = pending[cursor];
            if (matches(index)) { fx.index = index; break; }
            std::array<char, 32> text {};
            if (config(index, "container_count", text.data(), int(text.size())))
                for (int child = 0, n = juce::jlimit(0, 4096, juce::String(text.data()).getIntValue()); child < n; ++child)
                {
                    const auto key = "container_item." + juce::String(child);
                    std::array<char, 32> address {};
                    if (config(index, key.toRawUTF8(), address.data(), int(address.size())))
                        pending.push_back(juce::String(address.data()).getIntValue());
                }
        }
    }
    if (fx.index >= 0) fx.guid = location.fxGuid;
    return fx;
}

static juce::String numberTrackName(juce::String name, const FxContext& fx)
{
    if (fx.trackUnitOrdinal > 0 && name.isNotEmpty())
        name << " " << juce::String(fx.trackUnitOrdinal).paddedLeft('0', 2);
    return name;
}

static juce::String getReaperName(const ReaperHostContext& host)
{
    if (auto* take = static_cast<MediaItem_Take*>(host.getReaperParent(2)))
        if (const auto getName = api<const char* (*)(MediaItem_Take*)>(host, "GetTakeName"))
            if (const auto* name = getName(take); name != nullptr && *name != '\0')
                return juce::String::fromUTF8(name);
    return trackName(host, static_cast<MediaTrack*>(host.getReaperParent(1)));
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

juce::String TrackContext::getDisplayName() const
{
#if JucePlugin_Build_VST3
    if (const auto host = getReaperHost())
        if (auto name = getReaperName(*host); name.isNotEmpty()) return name;
#endif
    const juce::ScopedLock guard(contextLock);
    return trackName;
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
