#include "Plugins/PluginScanner.h"
#include "Plugins/ScanWorker.h"
#include "Plugins/WineBridge.h"
#include "Settings/AppSettings.h"

namespace
{
    constexpr int currentScannerVersion = 2;   // 2 = out-of-process scanning
}

PluginScanner::PluginScanner (AudioPluginFormatManager& fm, KnownPluginList& kl)
    : Thread ("NeuralChain plugin scan"), formatManager (fm), knownList (kl)
{
}

PluginScanner::~PluginScanner()
{
    cancelPendingUpdate();
    stopThread (15000);
}

//==============================================================================
bool PluginScanner::isNeuralDSP (const PluginDescription& d)
{
    return d.manufacturerName.containsIgnoreCase ("Neural DSP")
        || d.manufacturerName.containsIgnoreCase ("NeuralDSP");
}

bool PluginScanner::looksLikeNeuralDSPPath (const String& path)
{
    return path.containsIgnoreCase ("Neural DSP") || path.containsIgnoreCase ("NeuralDSP");
}

String PluginScanner::categoryOf (const PluginDescription& d)
{
    if (d.isInstrument)
        return "Instrument";

    auto hint = d.name + " " + d.category;
    if (hint.containsWholeWordIgnoreCase ("amp") || hint.containsWholeWordIgnoreCase ("cab")
        || hint.containsWholeWordIgnoreCase ("cabinet") || hint.containsWholeWordIgnoreCase ("amplifier")
        || isNeuralDSP (d))
        return "Amp/Cab";

    return "Effect";
}

String PluginScanner::getStatusText() const
{
    const ScopedLock sl (statusLock);
    return statusText;
}

String PluginScanner::getBottlesSummary() const
{
    const ScopedLock sl (statusLock);
    return bottlesSummary;
}

void PluginScanner::setStatus (const String& s)
{
    {
        const ScopedLock sl (statusLock);
        statusText = s;
    }
    triggerAsyncUpdate();
}

File PluginScanner::getProfileFileFor (const String& pluginFileOrIdentifier) const
{
    return AppSettings::get().getProfilesDir()
               .getChildFile (String::toHexString (pluginFileOrIdentifier.hashCode64()) + ".xml");
}

//==============================================================================
void PluginScanner::loadCache()
{
    if (auto xml = parseXML (AppSettings::get().getPluginCacheFile()))
        knownList.recreateFromXml (*xml);

    loadIgnored();
    loadSkipped();
    resetLegacyBlacklist();

    if (AppSettings::get().isNeuralDspOnly())
        pruneNonNeural();
}

void PluginScanner::saveCache() const
{
    if (auto xml = knownList.createXml())
        AppSettings::get().getPluginCacheFile().replaceWithText (xml->toString());

    saveIgnored();
    saveSkipped();
}

/** Blacklist entries written by the old in-process scanner (versions 0.1 - 0.2) are unreliable: whatever plugin was
    being scanned when the app died for any reason got the blame, and the entries were never retried. With the
    worker-process scanner a crash can be attributed exactly, so the old entries are dropped once. */
void PluginScanner::resetLegacyBlacklist()
{
    if (AppSettings::get().getScannerVersion() >= currentScannerVersion)
        return;

    const auto old = knownList.getBlacklistedFiles();
    for (auto& f : old)
        Logger::writeToLog ("Retrying plugin blacklisted by the old in-process scanner: " + f);

    knownList.clearBlacklistedFiles();
    AppSettings::get().getDeadMansFile().deleteFile();
    AppSettings::get().setScannerVersion (currentScannerVersion);
    AppSettings::get().save();
}

void PluginScanner::pruneNonNeural()
{
    for (auto& d : knownList.getTypes())
        if (! isNeuralDSP (d))
            knownList.removeType (d);
}

//==============================================================================
// Ignore list: plugins that turned out not to be Neural DSP (or failed cleanly) and have not changed since.

void PluginScanner::loadIgnored()
{
    const ScopedLock sl (ignoredLock);
    ignored.clear();

    StringArray lines;
    lines.addLines (AppSettings::get().getIgnoredPluginsFile().loadFileAsString());

    for (auto& line : lines)
    {
        const int sep = line.lastIndexOfChar ('|');
        if (sep > 0)
            ignored[line.substring (0, sep)] = line.substring (sep + 1).getLargeIntValue();
    }
}

void PluginScanner::saveIgnored() const
{
    StringArray lines;
    {
        const ScopedLock sl (ignoredLock);
        for (auto& [path, time] : ignored)
            lines.add (path + "|" + String (time));
    }

    AppSettings::get().getIgnoredPluginsFile().replaceWithText (lines.joinIntoString ("\n"));
}

bool PluginScanner::isIgnored (const File& f) const
{
    const ScopedLock sl (ignoredLock);
    auto it = ignored.find (f.getFullPathName());
    return it != ignored.end() && it->second == f.getLastModificationTime().toMilliseconds();
}

void PluginScanner::addIgnored (const File& f)
{
    const ScopedLock sl (ignoredLock);
    ignored[f.getFullPathName()] = f.getLastModificationTime().toMilliseconds();
}

void PluginScanner::clearIgnored()
{
    {
        const ScopedLock sl (ignoredLock);
        ignored.clear();
    }
    AppSettings::get().getIgnoredPluginsFile().deleteFile();
}

//==============================================================================
// Skipped list: files that crashed or hung a worker, with the reason

void PluginScanner::loadSkipped()
{
    const ScopedLock sl (skippedLock);
    skipped.clear();

    if (auto xml = parseXML (AppSettings::get().getSkippedFile()))
        for (auto* e : xml->getChildWithTagNameIterator ("SKIPPED"))
            skipped[e->getStringAttribute ("path")] = e->getStringAttribute ("reason");
}

void PluginScanner::saveSkipped() const
{
    XmlElement root ("SKIPPEDPLUGINS");
    {
        const ScopedLock sl (skippedLock);
        for (auto& [path, reason] : skipped)
        {
            auto* e = root.createNewChildElement ("SKIPPED");
            e->setAttribute ("path", path);
            e->setAttribute ("reason", reason);
        }
    }

    root.writeTo (AppSettings::get().getSkippedFile());
}

void PluginScanner::addSkipped (const String& path, const String& reason)
{
    {
        const ScopedLock sl (skippedLock);
        skipped[path] = reason;
    }
    knownList.addToBlacklist (path);
    Logger::writeToLog ("Plugin skipped - " + reason + ": " + path);
}

std::vector<PluginScanner::SkippedPlugin> PluginScanner::getSkipped() const
{
    std::vector<SkippedPlugin> out;
    const ScopedLock sl (skippedLock);

    for (auto& path : knownList.getBlacklistedFiles())
    {
        auto it = skipped.find (path);
        out.push_back ({ path, it != skipped.end() ? it->second : String ("crashed an earlier scan") });
    }

    return out;
}

void PluginScanner::retrySkipped()
{
    if (isThreadRunning())
        return;

    {
        const ScopedLock sl (skippedLock);
        skipped.clear();
    }

    knownList.clearBlacklistedFiles();
    saveCache();
    startScan (false);
}

//==============================================================================
FileSearchPath PluginScanner::buildSearchPath() const
{
    FileSearchPath path;

    auto addDir = [&path] (const File& f)
    {
        if (f != File() && f.isDirectory())
            path.addIfNotAlreadyThere (f);
    };

    addDir (File (SystemStats::getEnvironmentVariable ("CommonProgramFiles", "C:\\Program Files\\Common Files")).getChildFile ("VST3"));
    addDir (File (SystemStats::getEnvironmentVariable ("CommonProgramFiles(x86)", "C:\\Program Files (x86)\\Common Files")).getChildFile ("VST3"));

    const auto local = SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (local.isNotEmpty())
        addDir (File (local).getChildFile ("Programs").getChildFile ("Common").getChildFile ("VST3"));

    for (auto& folder : AppSettings::get().getCustomPluginFolders())
        addDir (File (folder));

    StringArray envDirs;
    envDirs.addTokens (SystemStats::getEnvironmentVariable ("VST3_PATH", {}), ";", "\"");
    envDirs.removeEmptyStrings();
    for (auto& d : envDirs)
        addDir (File (d.trim()));

    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto defaults = formatManager.getFormat (i)->getDefaultLocationsToSearch();
        for (int j = 0; j < defaults.getNumPaths(); ++j)
            addDir (defaults[j]);
    }

    return path;
}

PluginScanner::VendorHint PluginScanner::vendorHint (const String& pluginPath)
{
    if (looksLikeNeuralDSPPath (pluginPath))
        return VendorHint::yes;

    const File f (pluginPath);
    if (! f.isDirectory())
        return VendorHint::unknown;

    const auto info = f.getChildFile ("Contents").getChildFile ("moduleinfo.json");
    if (! info.existsAsFile())
        return VendorHint::unknown;

    const auto json = JSON::parse (info);
    String vendor = json["Factory Info"]["Vendor"].toString();

    if (vendor.isEmpty())
        if (auto* classes = json["Classes"].getArray())
            for (auto& c : *classes)
                if (c["Vendor"].toString().isNotEmpty())
                {
                    vendor = c["Vendor"].toString();
                    break;
                }

    if (vendor.isEmpty())
        return VendorHint::unknown;

    return (vendor.containsIgnoreCase ("Neural DSP") || vendor.containsIgnoreCase ("NeuralDSP"))
               ? VendorHint::yes : VendorHint::no;
}

//==============================================================================
int PluginScanner::runWorker (const char* mode, const String& pluginPath, const File& resultFile, int timeoutMs, bool& timedOut)
{
    timedOut = false;
    resultFile.deleteFile();

    StringArray args;
    args.add (File::getSpecialLocation (File::currentExecutableFile).getFullPathName());
    args.add (mode);
    args.add (pluginPath);
    args.add (resultFile.getFullPathName());

    ChildProcess child;
    if (! child.start (args, 0))
    {
        Logger::writeToLog ("Could not start the scanner process for " + pluginPath);
        return -1;
    }

    const auto deadline = Time::getMillisecondCounter() + (uint32) timeoutMs;

    while (! child.waitForProcessToFinish (100))
    {
        if (threadShouldExit())
        {
            child.kill();
            return -1;
        }

        if (Time::getMillisecondCounter() > deadline)
        {
            timedOut = true;
            child.kill();
            child.waitForProcessToFinish (2000);
            return -1;
        }
    }

    return (int) child.getExitCode();
}

PluginScanner::ScanResult PluginScanner::scanInChildProcess (const String& pluginPath, OwnedArray<PluginDescription>& found)
{
    const auto resultFile = AppSettings::get().getDataDir()
                                .getChildFile ("scan-" + String::toHexString (Random::getSystemRandom().nextInt64()) + ".xml");
    bool timedOut = false;
    // a plugin through yabridge starts Wine first: the first load of a bottle can take a while
    const bool throughWine = pluginPath.contains ("/yabridge/");
    const int timeoutS = throughWine ? 240 : 90;
    const int code = runWorker (ScanWorker::flag, pluginPath, resultFile, timeoutS * 1000, timedOut);

    if (timedOut)
    {
        resultFile.deleteFile();
        addSkipped (pluginPath, "it did not finish loading within " + String (timeoutS) + " s"
                                + (throughWine ? String (" (Wine / yabridge)") : String()));
        return ScanResult::crashed;
    }

    if (code == 0)
    {
        if (auto xml = parseXML (resultFile))
            for (auto* e : xml->getChildWithTagNameIterator ("PLUGIN"))
            {
                auto d = std::make_unique<PluginDescription>();
                if (d->loadFromXml (*e))
                    found.add (d.release());
            }

        resultFile.deleteFile();
        return ScanResult::ok;
    }

    resultFile.deleteFile();

    if (code == ScanWorker::resultWriteFailed)
    {
        // our own problem (disk full, file locked by an antivirus ...), not the plugin's: try again next scan
        Logger::writeToLog ("Plugin scan result could not be written for " + pluginPath);
        return ScanResult::retry;
    }

    if (code < 0 || code == 1 || code == 2)
        return ScanResult::failed;   // cancelled, or a clean exit with nothing loadable

    addSkipped (pluginPath, ScanWorker::describeExitCode ((uint32) code));
    return ScanResult::crashed;
}

bool PluginScanner::isProfileUpToDate (const String& pluginPath) const
{
    auto xml = parseXML (getProfileFileFor (pluginPath));
    return xml != nullptr
        && xml->getIntAttribute ("version") == ScanWorker::profileVersion
        && xml->getStringAttribute ("fileTime").getLargeIntValue() == File (pluginPath).getLastModificationTime().toMilliseconds();
}

void PluginScanner::profilePlugins()
{
    AppSettings::get().getProfilesDir().createDirectory();

    StringArray files;
    for (auto& d : knownList.getTypes())
        if (isNeuralDSP (d))
            files.addIfNotAlreadyThere (d.fileOrIdentifier);

    for (int i = 0; i < files.size() && ! threadShouldExit(); ++i)
    {
        const auto& path = files[i];
        if (isProfileUpToDate (path))
            continue;

        progress = (float) i / (float) jmax (1, files.size());
        setStatus ("Analysing: " + File (path).getFileNameWithoutExtension());

        const auto profileFile = getProfileFileFor (path);
        bool timedOut = false;
        const int code = runWorker (ScanWorker::profileFlag, path, profileFile, path.contains ("/yabridge/") ? 300000 : 180000, timedOut);

        if (code == 0)
            Logger::writeToLog ("Profiled " + File (path).getFileNameWithoutExtension() + " -> " + profileFile.getFileName());
        else if (! threadShouldExit())
            Logger::writeToLog ("Could not analyse " + path + " (" + (timedOut ? String ("timed out") : ScanWorker::describeExitCode ((uint32) code))
                                + ") - its modules are not available");
    }
}

//==============================================================================
void PluginScanner::startScan (bool forceFullRescan)
{
    if (isThreadRunning())
        return;

    if (forceFullRescan)
    {
        knownList.clear();
        knownList.clearBlacklistedFiles();
        clearIgnored();
        {
            const ScopedLock sl (skippedLock);
            skipped.clear();
        }
        AppSettings::get().getProfilesDir().deleteRecursively();
        AppSettings::get().getDeadMansFile().deleteFile();
    }

    neuralOnly = AppSettings::get().isNeuralDspOnly();
    progress = 0.0f;
    finishedFlag = false;
    startThread();
}

void PluginScanner::run()
{
    // Linux: plugins installed in Bottles become Linux VST3s through yabridge (~/.vst3/yabridge) - link new ones first
    if (WineBridge::isSupported())
    {
        setStatus ("Linking Windows plugins from Bottles (yabridge) ...");
        const auto summary = WineBridge::linkBottles ([this] { return threadShouldExit(); });
        Logger::writeToLog (summary);
        {
            const ScopedLock sl (statusLock);
            bottlesSummary = summary;
        }
        if (threadShouldExit())
        {
            finishedFlag = true;
            triggerAsyncUpdate();
            return;
        }
    }

    const auto searchPath = buildSearchPath();
    const bool onlyNeural = neuralOnly.load();
    const int numFormats = formatManager.getNumFormats();

    Logger::writeToLog (String ("Plugin scan started (") + (onlyNeural ? "Neural DSP only" : "all vendors")
                        + "). Search path: " + searchPath.toString());

    int loadedCount = 0, skippedByVendor = 0;

    for (int f = 0; f < numFormats && ! threadShouldExit(); ++f)
    {
        auto* format = formatManager.getFormat (f);
        const auto files = format->searchPathsForPlugins (searchPath, true, true);

        for (int i = 0; i < files.size() && ! threadShouldExit(); ++i)
        {
            progress = ((float) f + (float) i / (float) jmax (1, files.size())) / (float) numFormats;
            const auto& path = files[i];
            const File file (path);

            if (knownList.getBlacklistedFiles().contains (path))
                continue;

            if (WineBridge::isInsideWinePrefix (path))
                continue;   // a Windows binary inside a bottle: loaded through its yabridge copy instead

            if (onlyNeural)
            {
                if (isIgnored (file))
                    continue;

                if (vendorHint (path) == VendorHint::no)
                {
                    ++skippedByVendor;
                    continue;
                }
            }

            if (knownList.isListingUpToDate (path, *format))
                continue;

            setStatus ("Scanning: " + file.getFileNameWithoutExtension());

            OwnedArray<PluginDescription> found;
            const auto result = scanInChildProcess (path, found);
            ++loadedCount;

            if (threadShouldExit())
                break;

            if (result == ScanResult::ok && ! found.isEmpty())
            {
                bool anyNeural = false;

                for (auto* d : found)
                {
                    if (isNeuralDSP (*d))
                        anyNeural = true;

                    if (! onlyNeural || isNeuralDSP (*d))
                        knownList.addType (*d);
                }

                if (onlyNeural && ! anyNeural)
                    addIgnored (file);   // never load this file again unless it changes
            }
            else if (result == ScanResult::failed)
            {
                Logger::writeToLog ("Plugin skipped (nothing loadable in the file): " + path);
                if (onlyNeural)
                    addIgnored (file);
            }

            saveCache();   // keep progress even if the app is closed mid-scan
        }
    }

    // Drop plugins whose files have been uninstalled
    for (auto& d : knownList.getTypes())
        for (int i = 0; i < numFormats; ++i)
            if (auto* fmt = formatManager.getFormat (i); fmt->getName() == d.pluginFormatName)
                if (! fmt->doesPluginStillExist (d))
                    knownList.removeType (d);

    Logger::writeToLog ("Plugin scan finished. " + String (knownList.getNumTypes()) + " plugins known, "
                        + String (loadedCount) + " loaded this scan, " + String (skippedByVendor) + " skipped by vendor, "
                        + String (knownList.getBlacklistedFiles().size()) + " skipped after crashing.");

    saveCache();

    if (! threadShouldExit())
        profilePlugins();

    progress = 1.0f;
    setStatus ({});
    finishedFlag = true;
    triggerAsyncUpdate();
}

void PluginScanner::handleAsyncUpdate()
{
    if (finishedFlag.exchange (false))
    {
        saveCache();
        if (onFinished) onFinished();
    }
    else if (onProgress)
    {
        onProgress();
    }
}
