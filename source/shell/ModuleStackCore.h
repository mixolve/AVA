#pragma once

#include <array>
#include <algorithm>
#include <cstdint>
#include <vector>

// A slot is a position in a single crossover band's actual signal path.
// IDs 0..13 are the original processors; copy IDs start at 14 and are unique
// within the plugin instance. Added types have reserved negative original UIDs;
// 'created' is monotonic per band and type.
namespace ava::module_stack {
// Existing positive original/copy UIDs never move when a type is added.
inline constexpr int originalCount = 14;
inline constexpr int typeCount = 22;
// 9 is not used: the numbers are saved in projects, so the others keep theirs.
inline constexpr bool typeExists(int type) { return type >= 0 && type < typeCount && type != 9; }
// DYN-S has no original processor: every one of them is a copy.
inline constexpr int copyOnlyType = 21;
inline constexpr int originalUid(int type) { return type < originalCount ? type : originalCount - type - 2; }
inline constexpr int maximumSlotsPerBand = 64;
struct Slot {
    int uid = -1;
    int type = 0;
    int created = 1;
    bool enabled = true; // Independent BP (false = bypassed)
    bool shown = false;  // Added to the band: visible in MODULES
    int cell = -1;       // Fixed position in the visible chain; hidden originals have no cell.
    bool operator==(const Slot&) const = default;
};
// Only a shown module that is not bypassed may run DSP.
inline bool processingActive(const Slot& slot) noexcept { return slot.shown && slot.enabled; }
using Order = std::vector<Slot>;
template<class ModuleOrder>
inline Order initial(const ModuleOrder& order) {
    Order result;
    result.reserve(typeCount);
    for (auto type : order) result.push_back({originalUid(type), type, 1, true, false});
    for (int type=originalCount; type<typeCount; ++type)
        if (type != copyOnlyType) result.push_back({originalUid(type),type,1,true,false});
    return result;
}
inline const Slot* find(const Order& order, int uid) {
    const auto it = std::find_if(order.begin(),order.end(),[uid](const Slot& s){ return s.uid == uid; });
    return it == order.end() ? nullptr : &*it;
}
inline Slot* find(Order& order,int uid) {
    const auto it = std::find_if(order.begin(),order.end(),[uid](const Slot& s){ return s.uid == uid; });
    return it == order.end() ? nullptr : &*it;
}
inline bool insertCopy(Order& order, int type, int newUid, int serial)
{
    if (newUid < originalCount || !typeExists(type) || serial < 2
        || order.size() >= maximumSlotsPerBand || find(order, newUid) != nullptr)
        return false;
    const auto source = std::find_if(order.begin(), order.end(), [type](const Slot& slot) { return slot.type == type; });
    order.insert(source == order.end() ? source : source + 1, Slot{newUid, type, serial, true, true});
    return true;
}
inline bool remove(Order& order,int uid) {
    const auto it=std::find_if(order.begin(),order.end(),[uid](const Slot& s){return s.uid==uid;});
    if(it==order.end())return false;
    order.erase(it);return true;
}
inline bool reorder(Order& order,const std::vector<int>& ids) {
    if (ids.size()!=order.size())return false;
    // Ignore an unchanged order: it must not trigger a render-graph rebuild.
    if (std::equal(ids.begin(), ids.end(), order.begin(),
                   [](int uid, const Slot& slot) { return uid == slot.uid; })) return false;
    Order changed;changed.reserve(order.size());
    for(int uid:ids) {
        const auto* source=find(order,uid);
        if(source==nullptr || find(changed,uid)!=nullptr)return false;
        changed.push_back(*source);
    }
    order=std::move(changed);return true;
}
// Display position among currently existing slots of the same module type.
// Persistent created/UID identities remain independent from presentation.
// Number shown after the module name: 0 while the type has a single shown instance.
inline int shownNumber(const Order& order, int uid) {
    const auto* target = find(order, uid);
    if (target == nullptr) return 0;
    int count = 0, number = 0;
    for (const auto& slot : order) {
        if (slot.type != target->type || !slot.shown) continue;
        ++count;
        if (slot.uid == uid) number = count;
    }
    return count > 1 ? number : 0;
}
// The visible cells must follow DSP order. Keep the occupied positions when
// an existing stack is reordered, and allocate missing ones for
// edits received through unit linking.
inline void normaliseCells(Order& order)
{
    std::vector<int> positions;
    std::array<bool, maximumSlotsPerBand> occupied {};
    int shown = 0;
    for (auto& slot : order)
    {
        if (!slot.shown) { slot.cell = -1; continue; }
        ++shown;
        if (slot.cell >= 0 && slot.cell < maximumSlotsPerBand && !occupied[size_t(slot.cell)])
        {
            occupied[size_t(slot.cell)] = true;
            positions.push_back(slot.cell);
        }
    }
    int next = positions.empty() ? 0 : *std::max_element(positions.begin(), positions.end()) + 1;
    while (int(positions.size()) < shown)
    {
        if (next >= maximumSlotsPerBand) next = 0;
        if (!occupied[size_t(next)])
        {
            occupied[size_t(next)] = true;
            positions.push_back(next);
        }
        ++next;
    }
    std::sort(positions.begin(), positions.end());
    size_t index = 0;
    for (auto& slot : order)
        if (slot.shown) slot.cell = positions[index++];
}

inline int nextSerial(const Order& order,int type,int previous=1) {
    for(const auto& slot:order)if(slot.type==type)previous=std::max(previous,slot.created);
    return previous+1;
}
}
