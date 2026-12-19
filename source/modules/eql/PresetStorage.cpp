#include "PresetStorage.h"

#if JUCE_MAC || JUCE_LINUX
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {
juce::CriticalSection& catalogThreadLock() { static juce::CriticalSection lock; return lock; }
juce::InterProcessLock& catalogProcessLock() { static juce::InterProcessLock lock("mixolve.ava.eql.preset-catalog"); return lock; }
unsigned catalogLockDepth = 0; // guarded by catalogThreadLock
}
PresetCatalogTransaction::PresetCatalogTransaction(int timeoutMs) : threadLock(catalogThreadLock())
{
    if (catalogLockDepth != 0 || catalogProcessLock().enter(timeoutMs)) { ++catalogLockDepth; acquired = true; }
}
PresetCatalogTransaction::~PresetCatalogTransaction()
{
    if (acquired && --catalogLockDepth == 0) catalogProcessLock().exit();
}

static bool writeXmlToFile(const juce::XmlElement& element, const juce::File& file);

static juce::File getFilterPresetsDirectory()
{
    auto directory = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                         .getChildFile(presetStorageVendorFolder)
                         .getChildFile(presetStorageProductFolder);

    directory = directory.getChildFile(eqlPresetStorageModuleFolder)
                         .getChildFile(presetStorageRootFolder);
    directory.createDirectory();

    return directory;
}

static juce::String makePresetFileStem(const juce::String& presetName)
{
    return juce::File::createLegalFileName(presetName.trim()).trim();
}

static juce::File getPresetFileForName(const juce::File& directory, const juce::String& presetName)
{
    return directory.getChildFile(makePresetFileStem(presetName) + ".xml");
}

static bool containsFileNameIgnoreCase(const juce::StringArray& fileNames, const juce::String& fileName)
{
    for (const auto& candidate : fileNames)
    {
        if (candidate.equalsIgnoreCase(fileName))
            return true;
    }

    return false;
}

static juce::Array<juce::File> listPresetFiles(const juce::File& directory)
{
    auto files = directory.findChildFiles(juce::File::findFiles, false);
    files.removeIf([](const juce::File& file)
    {
        return !file.hasFileExtension("xml") || file.getFileName().containsAnyOf(":\\");
    });
    files.sort();
    return files;
}

static constexpr auto catalogStampAttribute = "catalog_stamp";

static juce::String scanCatalogStamp(const juce::File& directory)
{
    juce::StringArray entries;
    for (const auto& file : listPresetFiles(directory))
        entries.add(file.getFileName() + ":" + juce::String(file.getSize()) + ":"
            + juce::String(file.getLastModificationTime().toMilliseconds()));
    return "CATALOG\n" + entries.joinIntoString("\n");
}

static juce::File getCatalogFile(const juce::File& directory, const juce::XmlElement& preset)
{
    const auto name = preset.getStringAttribute("name").trim();
    const auto stored = preset.getStringAttribute(presetCatalogFileAttribute);
    if (stored.endsWithIgnoreCase(".xml") && !stored.containsAnyOf("/:\\")
        && stored.dropLastCharacters(4).trim() == name)
        return directory.getChildFile(stored);
    return getPresetFileForName(directory, name);
}

static bool writeXmlToFile(const juce::XmlElement& element, const juce::File& file)
{
    juce::TemporaryFile temporaryFile(file);

    if (auto outputStream = temporaryFile.getFile().createOutputStream())
    {
        outputStream->setPosition(0);
        outputStream->truncate();
        element.writeTo(*outputStream, {});
        outputStream->flush();
        if (outputStream->getStatus().failed())
            return false;
        outputStream.reset();
        return temporaryFile.overwriteTargetFileWithTemporary();
    }

    return false;
}

static std::unique_ptr<juce::XmlElement> loadXmlFile(const juce::File& file)
{
    if (! file.existsAsFile())
        return {};

    return juce::XmlDocument::parse(file);
}

static std::unique_ptr<juce::XmlElement> loadPresetFile(const juce::File& file, const juce::String& tag)
{
    auto xml = loadXmlFile(file);
    if (xml == nullptr || !xml->hasTagName(tag) || xml->getChildByName("eql_state") == nullptr)
        return {};
    return xml;
}

// The journal keeps the old collection until a durable commit marker exists.
// Readers recover it while holding the same interprocess catalog transaction.
static juce::File getCatalogJournal(const juce::File& directory)
{
    return directory.getChildFile(".catalog-transaction");
}

static bool syncCatalogDirectory(const juce::File& directory)
{
#if JUCE_MAC || JUCE_LINUX
    const auto descriptor = ::open(directory.getFullPathName().toRawUTF8(), O_RDONLY);
    if (descriptor < 0) return false;
    const auto result = ::fsync(descriptor) == 0;
    ::close(descriptor);
    return result;
#else
    juce::ignoreUnused(directory);
    return true;
#endif
}

static bool restoreCatalogFile(const juce::File& file, const juce::MemoryBlock& bytes)
{
    juce::TemporaryFile temporary(file);
    auto stream = temporary.getFile().createOutputStream();
    if (stream == nullptr) return false;
    stream->setPosition(0);
    stream->truncate();
    if (!stream->write(bytes.getData(), bytes.getSize())) return false;
    stream->flush();
    if (stream->getStatus().failed()) return false;
    stream.reset();
    return temporary.overwriteTargetFileWithTemporary();
}

static bool recoverPresetCatalog(const juce::File& directory)
{
    const auto journal = getCatalogJournal(directory);
    if (!journal.exists()) return true;
    const auto state = loadXmlFile(journal);
    if (state == nullptr || !state->hasTagName("CATALOG_TRANSACTION")) return false;
    const auto phase = state->getStringAttribute("phase");
    if (phase != "prepared" && phase != "committed") return false;
    if (phase == "prepared") {
        struct Entry { juce::File file; bool existed; juce::MemoryBlock bytes; };
        std::vector<Entry> entries;
        juce::StringArray names;
        for (const auto* item : state->getChildIterator()) {
            const auto name = item->getStringAttribute("file");
            if (!item->hasTagName("FILE") || name.isEmpty() || name.containsAnyOf("/:\\")
                || !name.endsWithIgnoreCase(".xml") || containsFileNameIgnoreCase(names, name)) return false;
            Entry entry {directory.getChildFile(name), item->getBoolAttribute("existed"), {}};
            if (entry.existed && !entry.bytes.fromBase64Encoding(item->getAllSubText())) return false;
            names.add(name);
            entries.push_back(std::move(entry));
        }
        for (const auto& entry : entries) {
            if (entry.existed) {
                if (!restoreCatalogFile(entry.file, entry.bytes)) return false;
            } else if (entry.file.exists() && !entry.file.deleteFile()) return false;
        }
        if (!syncCatalogDirectory(directory)) return false;
    }
    return journal.deleteFile() && syncCatalogDirectory(directory);
}

static bool writePresetCollectionToDirectory(const juce::File& directory,
                                             const juce::XmlElement& rootElement,
                                             const juce::String& presetElementTag)
{
    if (!recoverPresetCatalog(directory)) return false;
    const auto sourceStamp = rootElement.getStringAttribute(catalogStampAttribute);
    if (sourceStamp.isNotEmpty() && sourceStamp != scanCatalogStamp(directory)) return false;
    juce::StringArray expectedFileNames;

    // Check all filenames before changing files: legal-name conversion can
    // map two different preset names to the same file.
    for (auto* child : rootElement.getChildIterator())
    {
        if (! child->hasTagName(presetElementTag))
            continue;

        const auto presetName = child->getStringAttribute("name").trim();
        if (makePresetFileStem(presetName).isEmpty())
            return false;

        const auto fileName = getCatalogFile(directory, *child).getFileName();
        if (containsFileNameIgnoreCase(expectedFileNames, fileName))
            return false;

        expectedFileNames.add(fileName);
    }

    if (directory.createDirectory().failed())
        return false;

    struct Backup { juce::File file; juce::MemoryBlock bytes; };
    std::vector<Backup> backups;
    juce::StringArray originalNames;
    for (const auto& file : listPresetFiles(directory)) {
        const auto name = file.getFileNameWithoutExtension().trim();
        if (name.isEmpty() || containsFileNameIgnoreCase(originalNames, name) || !loadPresetFile(file, presetElementTag))
            continue;
        originalNames.add(name);
        Backup backup {file, {}};
        if (!file.loadFileAsData(backup.bytes)) return false;
        backups.push_back(std::move(backup));
    }
    if (sourceStamp.isNotEmpty() && sourceStamp != scanCatalogStamp(directory)) return false;
    juce::XmlElement journal("CATALOG_TRANSACTION");
    journal.setAttribute("phase", "prepared");
    for (const auto& backup : backups) {
        auto* entry = journal.createNewChildElement("FILE");
        entry->setAttribute("file", backup.file.getFileName());
        entry->setAttribute("existed", true);
        entry->addTextElement(backup.bytes.toBase64Encoding());
    }
    for (const auto& name : expectedFileNames) {
        if (std::any_of(backups.begin(), backups.end(), [&name](const auto& backup) {
            return backup.file.getFileName().equalsIgnoreCase(name);
        })) continue;
        // An unrelated file occupying a requested name must not be overwritten.
        if (directory.getChildFile(name).exists()) return false;
        auto* entry = journal.createNewChildElement("FILE");
        entry->setAttribute("file", name);
        entry->setAttribute("existed", false);
    }
    const auto journalFile = getCatalogJournal(directory);
    if (!writeXmlToFile(journal, journalFile) || !syncCatalogDirectory(directory)) return false;
    bool committed = false;
    const juce::ScopeGuard rollback {[&] {
        if (!committed) recoverPresetCatalog(directory);
    }};
    for (auto* child : rootElement.getChildIterator())
    {
        if (! child->hasTagName(presetElementTag))
            continue;

        const auto presetFile = getCatalogFile(directory, *child);

        auto presetCopy = std::make_unique<juce::XmlElement>(*child);
        presetCopy->removeAttribute(presetCatalogFileAttribute);
        presetCopy->removeAttribute(presetCatalogOriginalNameAttribute);
        presetCopy->removeAttribute(EqlModuleProcessor::filterPresetSelectedStateKey);

        if (auto* stateElement = presetCopy->getChildByName("eql_state"))
        {
            stateElement->removeAttribute(EqlModuleProcessor::filterPresetSelectedStateKey);
        }

        const auto originalName = child->getStringAttribute(presetCatalogOriginalNameAttribute);
        if (originalName.isNotEmpty()) presetCopy->setAttribute("name", originalName);
        if (const auto existing = loadPresetFile(presetFile, presetElementTag);
            existing != nullptr && presetCopy->isEquivalentTo(existing.get(), true))
            continue;
        if (! writeXmlToFile(*presetCopy, presetFile)) return false;
    }

    for (const auto& backup : backups)
        if (!containsFileNameIgnoreCase(expectedFileNames, backup.file.getFileName())) {
            juce::MemoryBlock current;
            if (!backup.file.loadFileAsData(current) || current != backup.bytes || !backup.file.deleteFile()) return false;
        }
    if (!syncCatalogDirectory(directory)) return false;
    journal.setAttribute("phase", "committed");
    if (!writeXmlToFile(journal, journalFile) || !syncCatalogDirectory(directory)) return false;
    committed = true;
    // A committed journal can safely be cleaned by the next reader if deletion fails.
    if (journalFile.deleteFile()) syncCatalogDirectory(directory);
    return true;
}

static std::unique_ptr<juce::XmlElement> loadPresetCollectionFromDirectory(const juce::File& directory,
                                                                           const juce::String& rootTag,
                                                                           const juce::String& presetElementTag)
{
    const auto stamp = scanCatalogStamp(directory);
    const auto presetFiles = listPresetFiles(directory);
    auto collection = std::make_unique<juce::XmlElement>(rootTag);
    collection->setAttribute(catalogStampAttribute, stamp);

    for (const auto& presetFile : presetFiles)
    {
        const auto presetName = presetFile.getFileNameWithoutExtension().trim();
        if (presetName.isEmpty() || findPresetElement(*collection, presetName) != nullptr) continue;
        auto presetXml = loadPresetFile(presetFile, presetElementTag);
        if (presetXml == nullptr) continue;

        presetXml->setAttribute(presetCatalogFileAttribute, presetFile.getFileName());
        presetXml->setAttribute(presetCatalogOriginalNameAttribute, presetXml->getStringAttribute("name").trim());
        presetXml->setAttribute("name", presetName);
        collection->addChildElement(presetXml.release());
    }

    return stamp == scanCatalogStamp(directory) ? std::move(collection) : nullptr;
}

juce::XmlElement* findPresetElement(juce::XmlElement& rootElement, const juce::String& presetName)
{
    for (auto* child : rootElement.getChildIterator())
    {
        if (child->hasTagName(presetTag) && child->getStringAttribute("name").equalsIgnoreCase(presetName))
            return child;
    }

    return nullptr;
}

juce::String getFilterPresetCatalogStamp()
{
    // All open editors and banks share one inexpensive directory poll.
    static juce::CriticalSection lock;
    static juce::String stamp;
    static uint32_t lastScan = 0;
    const juce::ScopedLock guard(lock);
    const auto now = juce::Time::getMillisecondCounter();
    if (lastScan != 0 && now - lastScan < 500) return stamp;
    lastScan = now;

    const auto directory = getFilterPresetsDirectory();
    if (getCatalogJournal(directory).exists())
    {
        const PresetCatalogTransaction transaction(0);
        if (!transaction || !recoverPresetCatalog(directory)) return {};
    }
    const auto current = scanCatalogStamp(directory);
    if (getCatalogJournal(directory).exists()) return {};
    stamp = current;
    return stamp;
}

std::unique_ptr<juce::XmlElement> loadFilterPresetsXml()
{
    const PresetCatalogTransaction transaction;
    if (!transaction || !recoverPresetCatalog(getFilterPresetsDirectory())) return {};
    return loadPresetCollectionFromDirectory(getFilterPresetsDirectory(),
                                             filterPresetsRootTag,
                                             presetTag);
}

bool writeFilterPresetsXml(const juce::XmlElement& rootElement)
{
    const PresetCatalogTransaction transaction;
    if (!transaction) return false;
    return writePresetCollectionToDirectory(getFilterPresetsDirectory(), rootElement, presetTag);
}

juce::ValueTree copySerializableState(EqlModuleProcessor& processor)
{
    auto state = processor.getValueTreeState().copyState();
    state.setProperty(EqlModuleProcessor::activeFilterCountStateKey, processor.getActiveFilterCount(), nullptr);
    return state;
}
