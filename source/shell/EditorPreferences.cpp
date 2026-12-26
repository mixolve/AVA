#include "EditorPreferences.h"
#include "EditorStateSchema.h"

#include "Processor.h"
#include "../modules/ana/Processor.h"

#include <array>
#include <mutex>
#include <unordered_map>

namespace
{
enum EditorPropertyPolicy { audioState = 0, viewState = 1, preservedPreference = 2 };
int editorPropertyPolicy(const juce::Identifier& property)
{
    auto policy = audioState;
    for (const auto* name : {
            AvaAudioProcessor::oscEnabledStateKey, AvaAudioProcessor::oscInputPortStateKey,
            AvaAudioProcessor::oscOutputHostStateKey, AvaAudioProcessor::oscOutputPortStateKey })
        if (property == juce::Identifier(name)) { policy = preservedPreference; break; }
    for (const auto* name : { "zoom_step", "dock_hidden", "scroll.routing.x", "scroll.routing.y", "control_help_enabled" })
        if (property == shell_editor_ui::key(name)) { policy = preservedPreference; break; }
    if (property == shell_editor_ui::controlTextureSeedKey) policy = preservedPreference;
    const auto name = property.toString();
    if (name.startsWith(shell_editor_ui::key("selected.").toString())
        || name.startsWith(shell_editor_ui::key("dock.meta.").toString())
        || property == shell_editor_ui::key("quick_access")
        || property == shell_editor_ui::key("plink")
        || property == shell_editor_ui::key("pinned_routing_order")
        || property == shell_editor_ui::pinnedUnitOrderKey) policy = preservedPreference;
    if (property == juce::Identifier(ava::modules::ana_module::Processor::editorWindowOpenStateKey)
        || property == juce::Identifier(ava::modules::ana_module::Processor::editorBoundsStateKey)
        // Root history already omits A/B memories. Nested instances serialize
        // them too; initialising those memories on first open is not an edit.
        || property == juce::Identifier(AvaAudioProcessor::abCompareSnapshotAStateKey)
        || property == juce::Identifier(AvaAudioProcessor::abCompareSnapshotBStateKey)
        || property == juce::Identifier(AvaAudioProcessor::abCompareActiveSlotStateKey)
        || name.startsWith("ava.editor.ui.")
        || (name.startsWith("ava.editor.eql.band_") && (name.endsWith(".filter_display_order") || name.endsWith(".filter_display_order.cells")))
        || (name.startsWith("ava.crossover.")
            && (name.endsWith(".visible_band_index") || name.endsWith(".has_ui_state"))))
        policy = static_cast<EditorPropertyPolicy>(policy | viewState);
    return policy;
}
}

void preserveEditorWindowState(juce::XmlElement& targetStateElement, const juce::ValueTree& sourceState)
{
    for (int index = targetStateElement.getNumAttributes(); --index >= 0;)
    {
        const auto name = targetStateElement.getAttributeName(index);
        if ((editorPropertyPolicy(juce::Identifier(name)) & preservedPreference) != 0 && !sourceState.hasProperty(name))
            targetStateElement.removeAttribute(name);
    }
    for (int index = 0; index < sourceState.getNumProperties(); ++index)
    {
        const auto property = sourceState.getPropertyName(index);
        if ((editorPropertyPolicy(property) & preservedPreference) != 0)
            targetStateElement.setAttribute(property.toString(), sourceState.getProperty(property).toString());
    }
}

// The places of the EQL filters in FILTERS. They number the filters, so they
// only fit the set of filters they were saved with.
static bool isFilterPlaceProperty(const juce::String& name)
{
    return !name.endsWith(".expanded")
        && (name.startsWith("ava.editor.eql.band_") || name.startsWith("ava.editor.ui.eql.copy.order."));
}

bool isEditorViewProperty(const juce::Identifier& property)
{
    return (editorPropertyPolicy(property) & viewState) != 0;
}

namespace
{
struct EmbeddedState
{
    std::unique_ptr<juce::XmlElement> xml;
    bool binary = false;
};
EmbeddedState decodeEmbeddedState(const juce::String& value)
{
    if (value.trimStart().startsWithChar('<')) return { juce::XmlDocument::parse(value), false };
    const auto header = value.upToFirstOccurrenceOf(".", false, false);
    if (header.isEmpty() || !header.containsOnly("0123456789")
        || header.getLargeIntValue() < 8 || header.getLargeIntValue() > value.length()) return {};
    juce::MemoryBlock binary;
    if (value.length() >= 16 && binary.fromBase64Encoding(value))
        return { juce::AudioProcessor::getXmlFromBinary(binary.getData(), static_cast<int>(binary.getSize())), true };
    return {};
}

bool isEmbeddedState(const juce::String& name)
{
    return name == AvaAudioProcessor::eqlModuleStateKey
        || name == AvaAudioProcessor::blockChainModuleStateKey || name == AvaAudioProcessor::dynModuleStateKey
        || name == "ava.routing.processor_states" || name == "state"
        || name == AvaAudioProcessor::abCompareSnapshotAStateKey || name == AvaAudioProcessor::abCompareSnapshotBStateKey;
}

// ANA window geometry lives inside the JSON module stack, unlike the root editor
// properties. Strip/preserve them there as well so moving or resizing an ANA window is
// not recorded as an audio edit or reverted by AVA's own history.
bool transformAnaStackPositions(juce::XmlElement& target, const juce::XmlElement* current)
{
    const auto* key = AvaAudioProcessor::moduleStackStateKey;
    if (!target.hasAttribute(key)) return false;
    auto targetStack = juce::JSON::parse(target.getStringAttribute(key));
    auto currentStack = current != nullptr ? juce::JSON::parse(current->getStringAttribute(key)) : juce::var();
    auto* root = targetStack.getDynamicObject();
    auto* liveRoot = currentStack.getDynamicObject();
    if (root == nullptr) return false;

    const auto transform = [](const juce::var& item, const juce::var& liveItem, const char* stateKey)
    {
        auto* object = item.getDynamicObject();
        if (object == nullptr) return false;
        auto saved = decodeEmbeddedState(object->getProperty(stateKey).toString());
        if (!saved.binary || saved.xml == nullptr || !saved.xml->hasTagName("ANA_PARAMETERS")) return false;
        auto* liveObject = liveItem.getDynamicObject();
        auto live = liveObject != nullptr ? decodeEmbeddedState(liveObject->getProperty(stateKey).toString()) : EmbeddedState {};
        bool changed = false;
        for (const auto* property : { ava::modules::ana_module::Processor::editorWindowOpenStateKey,
                                      ava::modules::ana_module::Processor::editorBoundsStateKey })
        {
            if (live.xml != nullptr && live.xml->hasTagName("ANA_PARAMETERS") && live.xml->hasAttribute(property))
            {
                const auto value = live.xml->getStringAttribute(property);
                if (!saved.xml->hasAttribute(property) || saved.xml->getStringAttribute(property) != value)
                { saved.xml->setAttribute(property, value); changed = true; }
            }
            else if (saved.xml->hasAttribute(property))
            { saved.xml->removeAttribute(property); changed = true; }
        }
        if (!changed) return false;
        juce::MemoryBlock encoded;
        juce::AudioProcessor::copyXmlToBinary(*saved.xml, encoded);
        object->setProperty(stateKey, encoded.toBase64Encoding());
        return true;
    };
    bool changed = false;
    const auto bands = root->getProperty("bands");
    const auto liveBands = liveRoot != nullptr ? liveRoot->getProperty("bands") : juce::var();
    if (const auto* items = bands.getArray())
    {
        const auto* liveItems = liveBands.getArray();
        for (int i = 0; i < items->size(); ++i)
            changed = transform(items->getReference(i), liveItems != nullptr && i < liveItems->size()
                ? liveItems->getReference(i) : juce::var(), "anaState") || changed;
    }
    const auto copies = root->getProperty("copies");
    const auto liveCopies = liveRoot != nullptr ? liveRoot->getProperty("copies") : juce::var();
    if (const auto* items = copies.getArray())
    {
        const auto* liveItems = liveCopies.getArray();
        for (const auto& item : *items)
        {
            auto* object = item.getDynamicObject();
            if (object == nullptr) continue;
            juce::var liveItem;
            if (liveItems != nullptr)
                for (const auto& candidate : *liveItems)
                    if (auto* other = candidate.getDynamicObject(); other != nullptr
                        && other->getProperty("id") == object->getProperty("id"))
                    { liveItem = candidate; break; }
            changed = transform(item, liveItem, "state") || changed;
        }
    }
    if (changed) target.setAttribute(key, juce::JSON::toString(targetStack, true));
    return changed;
}

// What a comparison of two history snapshots needs from one embedded state.
struct Digest
{
    juce::String text;         // the state without its views
    juce::StringArray places;  // the places of its EQL filters
};
std::shared_ptr<const Digest> digestEmbedded(const juce::String& value);

// Module states are binary XML attributes; routing contains XML with further
// binary instance states. Traverse both formats so nested windows obey history.
bool transformEditorViews(juce::XmlElement& target, const juce::XmlElement* current, bool onlyAna = false,
                          bool keepFilterPlaces = false)
{
    const auto isTransformed = [keepFilterPlaces](const juce::String& name)
    {
        return isEditorViewProperty(juce::Identifier(name)) && !(keepFilterPlaces && isFilterPlaceProperty(name));
    };
    bool changed = transformAnaStackPositions(target, current);
    if (!onlyAna)
    {
        for (int i = target.getNumAttributes(); --i >= 0;)
        {
            const auto name = target.getAttributeName(i);
            if (current == nullptr && name.startsWith("ava.crossover.") && !target.getBoolAttribute(name)
                && (name.endsWith(".auto_solo_enabled") || name.endsWith(".manual_solo_inclusive")
                    || name.contains(".manual_solo.")))
            { target.removeAttribute(name); changed = true; continue; }
            if (!isTransformed(name)) continue;
            if (current != nullptr && current->hasAttribute(name))
            {
                const auto value = current->getStringAttribute(name);
                if (target.getStringAttribute(name) != value) { target.setAttribute(name, value); changed = true; }
            }
            else { target.removeAttribute(name); changed = true; }
        }
        if (current != nullptr)
            for (int i = 0; i < current->getNumAttributes(); ++i)
            {
                const auto name = current->getAttributeName(i);
                if (isTransformed(name)
                    && (!target.hasAttribute(name) || target.getStringAttribute(name) != current->getStringAttribute(name)))
                { target.setAttribute(name, current->getStringAttribute(name)); changed = true; }
            }
    }
    for (int i = 0; i < target.getNumAttributes(); ++i)
    {
        const auto name = target.getAttributeName(i);
        if (!isEmbeddedState(name)) continue;
        if (current == nullptr && !onlyAna && !keepFilterPlaces)
        {
            const auto digest = digestEmbedded(target.getStringAttribute(name));
            if (target.getStringAttribute(name) != digest->text) { target.setAttribute(name, digest->text); changed = true; }
            continue;
        }
        auto nested = decodeEmbeddedState(target.getStringAttribute(name));
        if (nested.xml == nullptr) continue;
        auto source = current != nullptr ? decodeEmbeddedState(current->getStringAttribute(name)) : EmbeddedState {};
        if (!transformEditorViews(*nested.xml, source.xml.get(), onlyAna, keepFilterPlaces)) continue;
        if (nested.binary)
        {
            juce::MemoryBlock encoded;
            juce::AudioProcessor::copyXmlToBinary(*nested.xml, encoded);
            target.setAttribute(name, encoded.toBase64Encoding());
        }
        else target.setAttribute(name, nested.xml->toString());
        changed = true;
    }
    const auto autoSolo = crossover_ui::makeStatePropertyName("crossover", "auto_solo_enabled");
    if (!onlyAna && target.getBoolAttribute(autoSolo) && (current == nullptr || current->getBoolAttribute(autoSolo)))
        for (size_t band = 0; band < ava::crossover::Splitter::numRanges; ++band)
        {
            const auto id = AvaAudioProcessor::getCrossoverSoloParameterId(band);
            for (auto* parameter : target.getChildIterator())
                if (parameter->hasTagName("PARAM") && parameter->getStringAttribute("id") == id)
                {
                    auto value = juce::String("0");
                    if (current != nullptr)
                        for (const auto* source : current->getChildIterator())
                            if (source->hasTagName("PARAM") && source->getStringAttribute("id") == id)
                            { value = source->getStringAttribute("value"); break; }
                    if (parameter->getStringAttribute("value") != value)
                    { parameter->setAttribute("value", value); changed = true; }
                }
        }
    int index = 0;
    for (auto* child : target.getChildIterator())
    {
        const auto* source = current != nullptr ? current->getChildElement(index) : nullptr;
        if (current != nullptr && child->hasAttribute("id"))
        {
            source = nullptr;
            for (const auto* candidate : current->getChildIterator())
                if (candidate->hasTagName(child->getTagName())
                    && candidate->getStringAttribute("id") == child->getStringAttribute("id"))
                { source = candidate; break; }
        }
        if (source != nullptr && !source->hasTagName(child->getTagName())) source = nullptr;
        changed = transformEditorViews(*child, source, onlyAna, keepFilterPlaces) || changed;
        ++index;
    }
    return changed;
}

void collectFilterPlaces(const juce::XmlElement& state, juce::StringArray& places)
{
    for (int i = 0; i < state.getNumAttributes(); ++i)
    {
        const auto& name = state.getAttributeName(i);
        if (isFilterPlaceProperty(name)) places.add(name + "=" + state.getAttributeValue(i));
        else if (isEmbeddedState(name))
            places.addArray(digestEmbedded(state.getAttributeValue(i))->places);
    }
    for (const auto* child : state.getChildIterator())
        if (child->getNumAttributes() > 0 || child->getNumChildElements() > 0) collectFilterPlaces(*child, places);
}

std::unique_ptr<juce::XmlElement> decodeSnapshot(const juce::MemoryBlock& data)
{
    return juce::AudioProcessor::getXmlFromBinary(data.getData(), static_cast<int>(data.getSize()));
}

// Unpacking a large state takes a good part of a second, and almost all of it
// is the same from one history step to the next, so each embedded state is
// unpacked once. HISTORY compares on its own thread, hence the lock.
std::recursive_mutex& digestLock()
{
    static std::recursive_mutex mutex;
    return mutex;
}
std::shared_ptr<const Digest> digestEmbedded(const juce::String& value)
{
    static std::unordered_map<juce::String, std::shared_ptr<const Digest>> known;
    static size_t knownLength = 0;
    const std::scoped_lock lock(digestLock());
    if (const auto found = known.find(value); found != known.end()) return found->second;

    auto digest = std::make_shared<Digest>();
    digest->text = value;
    if (auto nested = decodeEmbeddedState(value); nested.xml != nullptr)
    {
        collectFilterPlaces(*nested.xml, digest->places);
        if (transformEditorViews(*nested.xml, nullptr))
        {
            if (nested.binary)
            {
                juce::MemoryBlock encoded;
                juce::AudioProcessor::copyXmlToBinary(*nested.xml, encoded);
                digest->text = encoded.toBase64Encoding();
            }
            else digest->text = nested.xml->toString();
        }
    }

    // Old states pile up while editing; this bounds the memory they take.
    constexpr size_t maximumKnownLength = 32 * 1024 * 1024;
    const auto length = size_t(value.length()) + size_t(digest->text.length());
    if (known.size() >= 1024 || knownLength + length > maximumKnownLength) { known.clear(); knownLength = 0; }
    knownLength += length;
    known.emplace(value, digest);
    return digest;
}

struct SnapshotDigest
{
    juce::MemoryBlock data;
    std::unique_ptr<juce::XmlElement> xml; // without its views
    juce::StringArray places;
};

// The last two snapshots: the new one of a step is the old one of the next.
std::shared_ptr<const SnapshotDigest> digestSnapshot(const juce::MemoryBlock& data)
{
    static std::array<std::shared_ptr<const SnapshotDigest>, 2> recent;
    const std::scoped_lock lock(digestLock());
    for (size_t index = 0; index < recent.size(); ++index)
        if (recent[index] != nullptr && recent[index]->data == data)
        {
            if (index != 0) std::swap(recent[0], recent[index]);
            return recent[0];
        }

    auto digest = std::make_shared<SnapshotDigest>();
    digest->data = data;
    digest->xml = decodeSnapshot(data);
    if (digest->xml != nullptr)
    {
        collectFilterPlaces(*digest->xml, digest->places);
        transformEditorViews(*digest->xml, nullptr);
    }
    recent[1] = std::move(recent[0]);
    recent[0] = std::move(digest);
    return recent[0];
}
}

bool filterPlacesDiffer(const juce::MemoryBlock& a, const juce::MemoryBlock& b)
{
    return digestSnapshot(a)->places != digestSnapshot(b)->places;
}

bool historySnapshotsMatchIgnoringViews(const juce::MemoryBlock& a, const juce::MemoryBlock& b)
{
    if (a == b) return true;
    const auto first = digestSnapshot(a), second = digestSnapshot(b);
    if (first->xml == nullptr || second->xml == nullptr) return false;
    return first->xml->isEquivalentTo(second->xml.get(), true);
}
void preserveEditorViewState(juce::XmlElement& target, const juce::XmlElement& current, const bool keepFilterPlaces)
{
    transformEditorViews(target, &current, false, keepFilterPlaces);
}

void preserveAnaWindowState(juce::XmlElement& target, const juce::XmlElement& current)
{
    transformEditorViews(target, &current, true);
}
