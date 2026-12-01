#include "Plugins/PluginScanner.h"
#include "Settings/AppSettings.h"

PluginScanner::PluginScanner (AudioPluginFormatManager& fm, KnownPluginList& kl)
    : Thread ("NeuralChain plugin scan"), formatManager (fm), knownList (kl)
{
}

PluginScanner::~PluginScanner()
{
    cancelPendingUpdate();
    stopThread (10000);
}

void PluginScanner::loadCache()
{
    if (auto xml = parseXML (AppSettings::get().getPluginCacheFile()))
        knownList.recreateFromXml (*xml);
}

void PluginScanner::saveCache() const
{
    if (auto xml = knownList.createXml())
        AppSettings::get().getPluginCacheFile().replaceWithText (xml->toString());
}

String PluginScanner::getCurrentPluginName() const
{
    const ScopedLock sl (nameLock);
    return currentName;
}

FileSearchPath PluginScanner::buildSearchPath() const
{
    FileSearchPath path;

    auto addDir = [&path] (const File& f)
    {
        if (f != File() && f.isDirectory())
            path.addIfNotAlreadyThere (f);
    };

    // Standard system-wide folders
    addDir (File (SystemStats::getEnvironmentVariable ("CommonProgramFiles", "C:\\Program Files\\Common Files")).getChildFile ("VST3"));
    addDir (File (SystemStats::getEnvironmentVariable ("CommonProgramFiles(x86)", "C:\\Program Files (x86)\\Common Files")).getChildFile ("VST3"));

    // Per-user installs
    const auto local = SystemStats::getEnvironmentVariable ("LOCALAPPDATA", {});
    if (local.isNotEmpty())
        addDir (File (local).getChildFile ("Programs").getChildFile ("Common").getChildFile ("VST3"));

    // User-added folders from settings
    for (auto& folder : AppSettings::get().getCustomPluginFolders())
        addDir (File (folder));

    // VST3_PATH environment variable (';'-separated)
    StringArray envDirs;
    envDirs.addTokens (SystemStats::getEnvironmentVariable ("VST3_PATH", {}), ";", "\"");
    envDirs.removeEmptyStrings();
    for (auto& d : envDirs)
        addDir (File (d.trim()));

    // Whatever JUCE itself considers default for each format
    for (int i = 0; i < formatManager.getNumFormats(); ++i)
    {
        auto defaults = formatManager.getFormat (i)->getDefaultLocationsToSearch();
        for (int j = 0; j < defaults.getNumPaths(); ++j)
            addDir (defaults[j]);
    }

    return path;
}

bool PluginScanner::isNeuralDSP (const PluginDescription& d)
{
    return d.manufacturerName.containsIgnoreCase ("Neural DSP");
}

String PluginScanner::categoryOf (const PluginDescription& d)
{
    if (d.isInstrument)
        return "Instrument";

    auto hint = d.name + " " + d.category;
    if (hint.containsWholeWordIgnoreCase ("amp") || hint.containsWholeWordIgnoreCase ("cab")
        || hint.containsWholeWordIgnoreCase ("cabinet") || hint.containsWholeWordIgnoreCase ("amplifier"))
        return "Amp/Cab";

    return "Effect";
}

void PluginScanner::startScan (bool forceFullRescan)
{
    if (isThreadRunning())
        return;

    if (forceFullRescan)
    {
        knownList.clear();
        knownList.clearBlacklistedFiles();
        AppSettings::get().getDeadMansFile().deleteFile();
    }

    progress = 0.0f;
    finishedFlag = false;
    startThread();
}

void PluginScanner::run()
{
    const auto searchPath = buildSearchPath();
    const auto deadMans = AppSettings::get().getDeadMansFile();
    const int numFormats = formatManager.getNumFormats();

    Logger::writeToLog ("Plugin scan started. Search path: " + searchPath.toString());

    for (int f = 0; f < numFormats && ! threadShouldExit(); ++f)
    {
        auto* format = formatManager.getFormat (f);

        // dontRescanIfAlreadyInList = true: files already in the list are only re-scanned
        // when their modification time changed.
        PluginDirectoryScanner scanner (knownList, *format, searchPath, true, deadMans, false);

        String name;
        while (! threadShouldExit() && scanner.scanNextFile (true, name))
        {
            progress = ((float) f + scanner.getProgress()) / (float) numFormats;
            {
                const ScopedLock sl (nameLock);
                currentName = name;
            }
            triggerAsyncUpdate();
        }

        for (auto& failed : scanner.getFailedFiles())
            Logger::writeToLog ("Plugin skipped (failed to load during scan): " + failed);
    }

    // Drop plugins whose files have been uninstalled
    for (auto& d : knownList.getTypes())
        for (int i = 0; i < numFormats; ++i)
            if (auto* fmt = formatManager.getFormat (i); fmt->getName() == d.pluginFormatName)
                if (! fmt->doesPluginStillExist (d))
                    knownList.removeType (d);

    for (auto& blacklisted : knownList.getBlacklistedFiles())
        Logger::writeToLog ("Blacklisted (crashed a previous scan): " + blacklisted);

    Logger::writeToLog ("Plugin scan finished. " + String (knownList.getNumTypes()) + " plugins known.");

    progress = 1.0f;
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
