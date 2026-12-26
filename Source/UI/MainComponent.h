#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Control/FootController.h"
#include "Modules/ModuleCatalog.h"
#include "Plugins/PluginScanner.h"
#include "Presets/PresetLibrary.h"
#include "Presets/Setlists.h"
#include "UI/AppView.h"
#include "UI/PluginWindow.h"
#include "UI/Theme.h"

/** Owns the audio / plugin back end, the preset library, the foot controller and the AppView, which it scales
    uniformly to the window size (designed for 1200 x 800, e.g. a 7.4" touch screen). */
class MainComponent final : public Component,
                            private ChangeListener,
                            private Timer
{
public:
    /** pluginMode: NeuralChain runs inside a DAW (VST3). The DAW owns the audio and MIDI (the plugin drives the engine's
        graph), presets / state live in the DAW project, and plugins are not scanned (the app's plugin list is used). */
    explicit MainComponent (bool pluginMode = false);
    ~MainComponent() override;

    ChainEngine& getEngine() noexcept                { return engine; }
    FootController& getFoot() noexcept               { return *foot; }
    /** Plugin version: everything the DAW project stores (the chain plus which library preset it is). */
    std::unique_ptr<XmlElement> createPluginState();
    void restorePluginState (const XmlElement&);

    void resized() override;
    void paint (Graphics&) override;
    bool keyPressed (const KeyPress&) override;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;

    void preferAsioOnFirstRun();
    void rebuildCatalog();
    void updateWarmPlugins();
    void ensureDefaultChain();
    int defaultChainBlocks = 0;   // > 0 while the default chain is being placed: how many blocks it gets

    // presets
    void loadPreset (int index);
    void stepPreset (int delta);
    void savePreset();
    void savePresetAt (int index);
    void deletePreset (int index);
    /** Loads plugin instances in the background for the presets that may come next (next / previous / same bank). */
    void prepareNeighbours (int index);
    bool scanSettled = false;   // the first plugin scan has finished
    void importPluginPreset (const PluginPresets::Entry&, const String& pluginName);
    void renamePreset();
    void newPreset();
    void importChain();
    /** Before another chain replaces this one: unsaved edits go into the preset they belong to (if autosave is on). */
    void keepEdits();
    /** Slot for a new or imported chain: the current one if it is empty, else the next empty one (-1: all used). */
    int slotForNewChain() const;
    void exportChain();
    void exportSession();
    void importSession();
    void rememberCurrent();
    void updateHeader();
    /** A/B: flips between the unsaved edits (A) and the saved preset (B). */
    void toggleCompare();
    int compareState() const;          // 0 nothing to compare, 1 edits to compare, 2 on A (edits), 3 on B (saved)
    void editTags (int index);
    std::unique_ptr<XmlElement> abStored;   // the side not on the engine right now
    bool abOnSaved = false;
    void showMenu();

    void togglePluginWindow (SlotProcessor*);
    /** Plugin windows that are still open count as edits: a change made in one is not reported before it closes. */
    void noteWindowEdits();
    /** The chain no longer counts as edited; closes the plugin windows, which would count as edits again. */
    void discardEdits();
    void toggleFullscreen();
    void updateStatus();
    void heartbeat (bool writeToDisk);
    void openCrashFolder();

    // Declaration order matters for destruction: the look-and-feel outlives all components,
    // and the engine outlives the editor windows, the foot controller and the view.
    const bool pluginMode;
    bool outOfProcess = false;
    NeuralLookAndFeel lnf;
    AudioPluginFormatManager formatManager;
    KnownPluginList knownList;
    AudioDeviceManager deviceManager;
    ChainEngine engine { formatManager, deviceManager };
    PluginScanner scanner { formatManager, knownList };
    ModuleCatalog catalog;
    PresetLibrary library;
    Setlists setlists;
    std::map<String, uint32> lastAutoRestart;   // plugin name -> when its crashed helper was last restarted (ms)
    void showSetlists();

    // GET READY (setlists): every preset of the active setlist checked, its plugins loaded and kept
    void getReady();
    String gigSignature() const;          // the presets of the active setlist, to notice changes
    String gigCheckedFor;
    StringArray gigProblems;
    int gigPresets = 0;
    bool gigAnnounce = false;             // tell the user when it is done

    /** Once a second: a lost foot controller or audio device shows as a red bar. */
    void updateAlerts();
    bool hadAudio = false;
    int secondsWithoutAudio = 0;
    double lastPpq = -1.0;
    String audioName, audioType, replacedAudio;   // the device in use / the one that vanished and was replaced
    void movePreset (int from, int to);   // drag in PRESETS (asked first when it replaces one)
    void adviseBufferSize();          // warns once when the audio buffer is below 64 samples
    /** Touch controls always on (menu, Ctrl+T, --touch at launch): hides the mouse pointer. Remembered. */
    void setTouchForced (bool on, bool tell = true);
    bool touchForced = false;
    int lastAdvisedBuffer = 0;
    std::vector<int> recentPresets;   // last presets played, newest first (prepared in the background too)
    std::unique_ptr<FootController> foot;
    std::map<SlotProcessor*, std::unique_ptr<PluginWindow>> windows;

    std::unique_ptr<AppView> view;

    int currentPreset = 0;
    String currentName { "New preset" };
    std::unique_ptr<FileChooser> chooser;
    uint32 startTimeMs = 0;
    int tick = 0;
    int lastLoggedXruns = 0;
    bool restoringSession = false, saveWhenLoaded = false, confirmedOverwrite = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
