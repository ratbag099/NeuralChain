#include "Settings/AppSettings.h"

static std::unique_ptr<AppSettings>& instancePtr()
{
    static std::unique_ptr<AppSettings> p;
    return p;
}

AppSettings& AppSettings::get()
{
    auto& p = instancePtr();
    if (p == nullptr)
        p.reset (new AppSettings());
    return *p;
}

void AppSettings::shutdown()
{
    if (auto& p = instancePtr())
    {
        p->save();
        p.reset();
    }
}

AppSettings::AppSettings()
{
    PropertiesFile::Options o;
    o.applicationName = "settings";
    o.filenameSuffix = ".xml";
    o.folderName = "NeuralChain";   // -> %APPDATA%\NeuralChain\settings.xml
    o.storageFormat = PropertiesFile::storeAsXML;
    o.millisecondsBeforeSaving = 500;
    props.setStorageParameters (o);
    getDataDir().createDirectory();
}

PropertiesFile& AppSettings::file()
{
    return *props.getUserSettings();
}

File AppSettings::getSettingsFile()
{
    return file().getFile();
}

File AppSettings::getDataDir() const
{
    return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("NeuralChain");
}

File AppSettings::getLogDir() const           { return getDataDir().getChildFile ("logs"); }
File AppSettings::getPluginCacheFile() const  { return getDataDir().getChildFile ("plugin-cache.xml"); }
File AppSettings::getDeadMansFile() const     { return getDataDir().getChildFile ("plugin-scan-deadman.txt"); }
File AppSettings::getAutosaveFile() const     { return getDataDir().getChildFile ("autosave.nchain"); }
File AppSettings::getIgnoredPluginsFile() const { return getDataDir().getChildFile ("plugin-ignored.txt"); }
File AppSettings::getCrashDir() const         { return getDataDir().getChildFile ("crashes"); }
File AppSettings::getSessionLockFile() const  { return getDataDir().getChildFile ("session.lock"); }
File AppSettings::getHeartbeatFile() const    { return getDataDir().getChildFile ("heartbeat.txt"); }

File AppSettings::getProfilesDir() const      { return getDataDir().getChildFile ("profiles"); }
File AppSettings::getPresetsDir() const       { return getDataDir().getChildFile ("presets"); }

var AppSettings::getValue (const String& key, const var& defaultValue)
{
    if (! file().containsKey (key))
        return defaultValue;
    return file().getValue (key);
}

void AppSettings::setValue (const String& key, const var& value)
{
    file().setValue (key, value);
}

File AppSettings::getSkippedFile() const      { return getDataDir().getChildFile ("plugin-skipped.xml"); }

bool AppSettings::isNeuralDspOnly()           { return file().getBoolValue ("neuralDspOnly", true); }
void AppSettings::setNeuralDspOnly (bool b)   { file().setValue ("neuralDspOnly", b); }

int AppSettings::getScannerVersion()          { return file().getIntValue ("scannerVersion", 1); }
void AppSettings::setScannerVersion (int v)   { file().setValue ("scannerVersion", v); }

StringArray AppSettings::getCustomPluginFolders()
{
    StringArray a;
    a.addTokens (file().getValue ("customPluginFolders"), "|", "");
    a.removeEmptyStrings();
    return a;
}

void AppSettings::setCustomPluginFolders (const StringArray& a)
{
    file().setValue ("customPluginFolders", a.joinIntoString ("|"));
}

std::unique_ptr<XmlElement> AppSettings::getAudioDeviceState()
{
    return file().getXmlValue ("audioDeviceState");
}

void AppSettings::setAudioDeviceState (const XmlElement* xml)
{
    if (xml != nullptr)
        file().setValue ("audioDeviceState", xml);
}

String AppSettings::getWindowState()          { return file().getValue ("windowState"); }
void AppSettings::setWindowState (const String& s) { file().setValue ("windowState", s); }

bool AppSettings::isDarkTheme()               { return file().getBoolValue ("darkTheme", true); }
void AppSettings::setDarkTheme (bool b)       { file().setValue ("darkTheme", b); }

File AppSettings::getLastChainDir()
{
    auto d = File (file().getValue ("lastChainDir"));
    return d.isDirectory() ? d : File::getSpecialLocation (File::userDocumentsDirectory);
}

void AppSettings::setLastChainDir (const File& d)  { file().setValue ("lastChainDir", d.getFullPathName()); }

void AppSettings::save()
{
    file().saveIfNeeded();
}
