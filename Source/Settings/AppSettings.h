#pragma once
#include "Common.h"

/** Persistent app settings plus the well-known paths under %APPDATA%\NeuralChain. */
class AppSettings
{
public:
    static AppSettings& get();
    static void shutdown();   // flush + release; call before JUCE shuts down

    // Paths
    File getDataDir() const;
    File getLogDir() const;
    File getPluginCacheFile() const;
    File getDeadMansFile() const;
    File getAutosaveFile() const;

    // Settings
    StringArray getCustomPluginFolders();
    void setCustomPluginFolders (const StringArray&);

    std::unique_ptr<XmlElement> getAudioDeviceState();
    void setAudioDeviceState (const XmlElement*);

    String getWindowState();
    void setWindowState (const String&);

    bool isDarkTheme();
    void setDarkTheme (bool);

    File getLastChainDir();
    void setLastChainDir (const File&);

    void save();

private:
    AppSettings();
    PropertiesFile& file();

    ApplicationProperties props;
};
