#include "UI/MainComponent.h"
#include "UI/Overlay.h"
#include "UI/MainMenuPanel.h"
#include "UI/TouchMenu.h"
#include "UI/SetlistBox.h"
#include "Presets/SessionFile.h"
#include "Audio/OutputEq.h"
#include "Audio/Recorder.h"
#include "Native/NativeBlocks.h"
#include "Audio/Tempo.h"
#include "Online/Tone3000.h"
#include "Plugins/RemoteHost.h"
#include "Presets/ChainFile.h"
#include "Settings/AppSettings.h"
#include "Settings/CrashHandler.h"
#include "Settings/SessionMonitor.h"

MainComponent::MainComponent (bool isPlugin)
    : pluginMode (isPlugin), library (AppSettings::get().getPresetsDir()),
      setlists (AppSettings::get().getPresetsDir().getSiblingFile ("setlists.xml"))
{
    startTimeMs = Time::getMillisecondCounter();
    LookAndFeel::setDefaultLookAndFeel (&lnf);   // (inside a DAW this is the plugin's own copy of JUCE)

    // --- plugin formats, cached plugin list, module catalog from earlier profiles
    // plugins in separate processes (experimental): a crashing plugin only takes its helper process down.
    // Not in the DAW plugin version (its helper would have to be the DAW).
    outOfProcess = ! pluginMode && (bool) AppSettings::get().getValue ("outOfProcess", false);
    if (outOfProcess)
        formatManager.addFormat (new RemoteFormat (std::make_unique<VST3PluginFormat>()));
    else
        formatManager.addFormat (new VST3PluginFormat());
    formatManager.addFormat (new NativeFormat());   // built-in NAM, IR, volume and utility blocks
    engine.setParallelLoading (outOfProcess);
    scanner.loadCache();
    rebuildCatalog();

    // --- audio device (restore the last setup; on first run prefer ASIO when drivers exist). The plugin version
    // never opens an interface: the DAW plays it.
    if (! pluginMode)
    {
        auto savedAudio = AppSettings::get().getAudioDeviceState();
        const auto audioError = deviceManager.initialise (2, 2, savedAudio.get(), true);
        if (audioError.isNotEmpty())
            Logger::writeToLog ("Audio device init: " + audioError);
        if (savedAudio == nullptr)
            preferAsioOnFirstRun();
        deviceManager.addChangeListener (this);
    }

    if (auto* dev = deviceManager.getCurrentAudioDevice())
        Logger::writeToLog ("Audio device: " + dev->getName() + " (" + dev->getTypeName() + "), "
                            + String (dev->getCurrentSampleRate()) + " Hz, buffer " + String (dev->getCurrentBufferSizeSamples()));

    // --- foot controller (MIDI)
    foot = std::make_unique<FootController> (deviceManager, engine);
    foot->onLoadPreset = [this] (int i) { loadPreset (i); };
    foot->getCurrentPreset = [this] { return currentPreset; };
    // only saved presets show on the pedals: a deleted slot reads "empty" even while its chain is still loaded
    foot->getPresetName = [this] (int i) { return ! library.exists (i) ? String() : (i == currentPreset ? currentName : library.nameOf (i)); };
    foot->setlists = &setlists;
    setlists.onChange = [this]
    {
        if (foot == nullptr)
            return;
        foot->sendChangeMessage();
        if (foot->getMode() == FootController::Mode::setlist)
            prepareNeighbours (currentPreset);   // the song's presets (it or the setlist changed)
    };
    foot->onSetlistMode = [this]
    {
        prepareNeighbours (currentPreset);
        if (! engine.isGapless())
            view->showMessage ("SETLIST: turn on gapless preset changes (AUDIO) so changes inside a song do not drop out.", 9000);
    };
    if (foot->hasLiveLogic())
        Logger::writeToLog ("Blackstar Live Logic found");

    engine.setMaxSpareInstances ((int) AppSettings::get().getValue ("spareInstances", 3));
    engine.setShareInstances ((bool) AppSettings::get().getValue ("shareInstances", true));
    engine.setGapless ((bool) AppSettings::get().getValue ("gapless", true));
    engine.setSpillover ((bool) AppSettings::get().getValue ("spillover", true));
    engine.setAutoArrange ((bool) AppSettings::get().getValue ("autoArrange", true));
    Metronome::get().loadFromSettings();
    OutputEq::get().setSettings (OutputEq::fromText (AppSettings::get().getValue ("outputEq", "").toString()));
    Looper::get().setLockedToTempo ((bool) AppSettings::get().getValue ("loopLock", false));
    Looper::get().setSyncedToClick ((bool) AppSettings::get().getValue ("loopSync", false));
    Looper::get().setMaxSeconds ((double) AppSettings::get().getValue ("loopMaxSeconds", Looper::defaultMaxSeconds));
    engine.setCabsOff ((bool) AppSettings::get().getValue ("cabsOff", false));
    Looper::get().setJoinMs ((int) AppSettings::get().getValue ("loopJoinMs", 10));
    Looper::get().setEndTrimMs ((int) AppSettings::get().getValue ("loopEndTrimMs", 0));

    // --- view
    view = std::make_unique<AppView> (engine, catalog, scanner, knownList, deviceManager, *foot, library);
    Timer::callAfterDelay (3000, [safe = SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->adviseBufferSize(); });

    // touch controls always on: from the menu (remembered) or --touch at launch (a Steam Deck launch option)
    if (! pluginMode)
        setTouchForced ((bool) AppSettings::get().getValue ("touchForced", false)
                         || JUCEApplicationBase::getCommandLineParameters().contains ("--touch"), false);
    addAndMakeVisible (*view);

    view->onMenu = [this] { showMenu(); };
    view->onPrevPreset = [this] { stepPreset (-1); };
    view->onNextPreset = [this] { stepPreset (1); };
    view->onLoadPreset = [this] (int i) { loadPreset (i); };
    view->onShowSetlists = [this] { showSetlists(); };
    view->onSavePresetAt = [this] (int i) { savePresetAt (i); };
    view->onDeletePreset = [this] (int i) { deletePreset (i); };
    view->onMovePreset = [this] (int from, int to) { movePreset (from, to); };
    view->onEditPresetTags = [this] (int i) { editTags (i); };
    view->getCompareState = [this] { return compareState(); };
    view->onCompare = [this] { toggleCompare(); };
    view->onImportPluginPreset = [this] (const PluginPresets::Entry& e, const String& plugin) { importPluginPreset (e, plugin); };
    view->onOpenPluginWindow = [this] (SlotProcessor* s) { togglePluginWindow (s); };

    engine.onSlotAboutToBeRemoved = [this] (SlotProcessor* s)
    {
        windows.erase (s);               // closes the editor before the plugin is destroyed / reused
        view->slotAboutToBeRemoved (s);
    };
    engine.onSlotReplaced = [this] (SlotProcessor* old, SlotProcessor* now)
    {
        windows.erase (old);
        view->slotReplaced (old, now);
    };
    engine.onMessage = [this] (const String& m) { view->showMessage (m, 9000); };

    // presets from another computer (a session from the desktop on the Steam Deck): the same plugin by name
    engine.relocatePlugin = [this] (const PluginDescription& wanted) -> std::optional<PluginDescription>
    {
        for (auto& d : knownList.getTypes())
            if (d.name.equalsIgnoreCase (wanted.name) && d.pluginFormatName == wanted.pluginFormatName
                  && (! File::isAbsolutePath (d.fileOrIdentifier) || File (d.fileOrIdentifier).exists()))
                return d;
        return std::nullopt;
    };
    RemoteHost::onCrashed = [safe = SafePointer<MainComponent> (this)] (const String& name)
    {
        if (safe == nullptr)
            return;

        // restart it by itself: the chain is rebuilt from its current state (unsaved edits included) and the dead
        // instance is not reused. Once per plugin in 30 s, so a plugin that crashes while loading cannot loop.
        auto& last = safe->lastAutoRestart[name];
        const auto now = Time::getMillisecondCounter();
        if (last != 0 && now - last < 30000)
        {
            safe->view->showMessage (name + " crashed again in its own process - NeuralChain kept running. Reload the preset to try again.", 15000);
            return;
        }
        last = now;

        Logger::writeToLog (name + " crashed in its helper process - restarting the chain");
        safe->view->showMessage (name + " crashed in its own process - restarting it ...", 8000);
        const bool wasDirty = safe->engine.isDirty();
        if (auto xml = safe->engine.createXml())
        {
            const auto error = safe->engine.loadFromXml (*xml);
            if (wasDirty)
                safe->engine.markDirtyAfterLoad();
            if (error.isNotEmpty())
                safe->view->showMessage (error, 9000);
        }
    };
    engine.addChangeListener (this);

    scanner.onFinished = [this]
    {
        scanSettled = true;
        rebuildCatalog();
        ensureDefaultChain();
    };

    setWantsKeyboardFocus (true);
    setSize (AppView::designWidth, AppView::designHeight);

    // --- restore the last session: the working state (with unsaved edits) and which preset it is
    currentPreset = jlimit (0, PresetLibrary::numPresets - 1, (int) AppSettings::get().getValue ("currentPreset", 0));
    currentName = AppSettings::get().getValue ("currentPresetName", "New preset").toString();

    if (pluginMode)
    {
        // the DAW restores the chain (restorePluginState); a new instance starts with the default chain
    }
    else if (auto xml = parseXML (AppSettings::get().getAutosaveFile()))
    {
        const auto error = engine.loadFromXml (*xml);
        if (error.isNotEmpty())
            view->showMessage (error, 9000);
        else
            restoringSession = true;

        // first start after 0.3: keep the old chain as preset 01A
        if (error.isEmpty() && xml->getIntAttribute ("version") < 3 && ! library.exists (0))
        {
            currentPreset = 0;
            currentName = "My chain";
            Timer::callAfterDelay (4000, [safe = SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr && ! safe->engine.isLoading())
                    safe->savePresetAt (0);
            });
        }
    }
    else if (library.exists (currentPreset))
    {
        String name;
        if (library.load (engine, currentPreset, name).isEmpty())
        {
            currentName = name;
            restoringSession = true;
        }
    }

    ensureDefaultChain();
    updateHeader();
    if (! pluginMode)
        scanner.startScan (false);   // the scanner runs copies of the app: not possible inside a DAW
    else if (catalog.getNumPlugins() == 0)
        view->showMessage ("No Neural DSP plugins known yet: open the NeuralChain app once so it can find them. "
                           "Built-in NAM and IR blocks work right away.", 15000);
    startTimerHz (15);

    const auto& previous = SessionMonitor::getPreviousSessionMessage();
    if (previous.isNotEmpty() && ! pluginMode)
        view->showMessage (previous + "  (menu: Crash reports and logs folder)", 15000);

    if (const auto problem = SessionFile::getImportProblem(); problem.isNotEmpty() && ! pluginMode)
        view->showMessage (problem, 20000);
}

MainComponent::~MainComponent()
{
    stopTimer();
    TouchMenu::dismissAll();
    deviceManager.removeChangeListener (this);
    engine.removeChangeListener (this);
    scanner.onFinished = nullptr;
    Recorder::get().shutdown();   // finish a running recording before the audio stops
    Tone3000::shutdown();         // stops sign-in polling and downloads

    if (! pluginMode)
    {
        if (! engine.isLoading())
            ChainFile::autosave (engine);
        rememberCurrent();
        AppSettings::get().setAudioDeviceState (deviceManager.createStateXml().get());
    }
    AppSettings::get().save();

    engine.onSlotAboutToBeRemoved = nullptr;
    engine.relocatePlugin = nullptr;
    engine.onSlotReplaced = nullptr;
    engine.onMessage = nullptr;
    RemoteHost::onCrashed = nullptr;
    windows.clear();
    view = nullptr;
    foot = nullptr;

    if (Desktop::getInstance().getKioskModeComponent() != nullptr && ! pluginMode)
        Desktop::getInstance().setKioskModeComponent (nullptr, false);

    if (&LookAndFeel::getDefaultLookAndFeel() == &lnf)   // another plugin instance may have set its own since
        LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::resized()
{
    const float scale = jmax (0.1f, jmin ((float) getWidth() / (float) AppView::designWidth,
                                          (float) getHeight() / (float) AppView::designHeight));

    view->setTransform (AffineTransform::scale (scale));
    view->setBounds (0, 0, roundToInt ((float) getWidth() / scale), roundToInt ((float) getHeight() / scale));
}

void MainComponent::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
}

bool MainComponent::keyPressed (const KeyPress& key)
{
    const bool cmd = key.getModifiers().isCommandDown();
    const auto c = key.getTextCharacter();

    if (key == KeyPress::F11Key)                          { toggleFullscreen(); return true; }
    if (key == KeyPress::escapeKey)
    {
        if (! view->closeOverlays() && Desktop::getInstance().getKioskModeComponent() != nullptr)
            toggleFullscreen();
        return true;
    }
    if (! cmd && c >= '1' && c <= '6')                    { foot->switchDown (c - '1', false); foot->switchUp (c - '1', false); return true; }
    if (cmd && key.getKeyCode() == 'T')                   { setTouchForced (! touchForced); return true; }   // Steam Input: a button sends Ctrl+T
    if (! cmd && (c == 't' || c == 'T'))                  { view->toggleTuner(); return true; }
    if (! cmd && (c == 's' || c == 'S'))                  { view->toggleStageView(); return true; }
    if (key == KeyPress::leftKey)                         { stepPreset (-1); return true; }
    if (key == KeyPress::rightKey)                        { stepPreset (1); return true; }
    if (cmd && key.getKeyCode() == 'S')                   { savePreset(); return true; }
    if (cmd && key.getKeyCode() == 'N')                   { newPreset(); return true; }
    if (cmd && key.getKeyCode() == 'O')                   { importChain(); return true; }

    return false;
}

//==============================================================================
void MainComponent::changeListenerCallback (ChangeBroadcaster* source)
{
    if (source == &engine)
    {
        updateHeader();

        if (restoringSession && ! engine.isLoading())
            restoringSession = false;

        if (defaultChainBlocks > 0 && engine.getNumSlots() >= defaultChainBlocks)
        {
            defaultChainBlocks = 0;
            engine.clearDirty();
        }

        // a chain built from a plugin preset is saved into its slot once all blocks are loaded
        if (saveWhenLoaded && ! engine.isLoading())
        {
            saveWhenLoaded = false;
            MessageManager::callAsync ([safe = SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->savePreset(); });
        }
    }
    else if (source == &deviceManager)
    {
        AppSettings::get().setAudioDeviceState (deviceManager.createStateXml().get());
        AppSettings::get().save();

        if (auto* dev = deviceManager.getCurrentAudioDevice())
            Logger::writeToLog ("Audio device changed: " + dev->getName() + " (" + dev->getTypeName() + "), "
                                + String (dev->getCurrentSampleRate()) + " Hz, buffer " + String (dev->getCurrentBufferSizeSamples()));
        adviseBufferSize();
    }
}

/** A new, empty preset gets Amp -> Cab -> EQ from the first plugin that has all three. */
void MainComponent::ensureDefaultChain()
{
    if (restoringSession || engine.isLoading() || engine.getNumSlots() > 0 || defaultChainBlocks > 0)
        return;

    auto core = catalog.defaultCore();

    // NAM + IR only once the scan is done and found no Neural DSP plugin (first start on Windows scans for a while)
    if (! core.empty() && core[0].isNative() && scanner.isScanning() && ! scanSettled)
        return;

    if (! core.empty())
    {
        Logger::writeToLog ("Default chain from " + core[0].plugin.name);
        // the amp first, then its cab and EQ next to it: they share the amp's instance instead of each loading one
        std::optional<ModuleSpec> cab, eq;
        if (core.size() > 1) cab = core[1];
        if (core.size() > 2) eq = core[2];
        // it is not an edit: changeListenerCallback clears "edited" once all of its blocks are there
        defaultChainBlocks = 1 + (cab ? 1 : 0) + (eq ? 1 : 0);
        engine.placeRig (core[0], cab, eq, { 0, 0, 2 });
    }
}

void MainComponent::timerCallback()
{
    ++tick;

    if (tick % 4 == 0)
    {
        updateStatus();
        updateHeader();
    }

    if (Recorder::get().finishIfRateChanged())
    {
        const auto text = "The sample rate changed, so the recording ended. Saved: " + Recorder::get().getFile().getFullPathName();
        Logger::writeToLog (text);
        view->showMessage (text, 12000);
    }

    if (tick % 15 == 0)
        for (auto* s : engine.getAllInOrder())
            if (s->takeBrokenAudio())
            {
                Logger::writeToLog (s->getName() + " sent broken audio (NaN / infinite) - its input is passed on instead");
                view->showMessage (s->getSpec().title() + " (" + s->getSpec().sourceName() + ") sent broken audio, so it is skipped while that lasts. "
                                   "If it does not come back, restart NeuralChain.", 15000);
            }

    if (tick % 15 == 0)
        updateAlerts();

    if (pluginMode)
        return;   // the session file, autosave and current preset belong to the app

    if (tick % 15 == 0)                            // once a second
        heartbeat (tick % 75 == 0);                // ...and to disk every 5 s

    if (tick % 450 == 0 && ! engine.isLoading())   // ~ every 30 s
    {
        ChainFile::autosave (engine);
        rememberCurrent();
    }
}

//==============================================================================
// Plugin version: the DAW project's state

std::unique_ptr<XmlElement> MainComponent::createPluginState()
{
    auto state = std::make_unique<XmlElement> ("NeuralChainPlugin");
    state->setAttribute ("preset", currentPreset);
    state->setAttribute ("name", currentName);
    state->setAttribute ("dirty", engine.isDirty() || ! windows.empty());
    if (auto chain = engine.createXml())
        state->addChildElement (chain.release());
    return state;
}

void MainComponent::restorePluginState (const XmlElement& state)
{
    currentPreset = jlimit (0, PresetLibrary::numPresets - 1, state.getIntAttribute ("preset", 0));
    currentName = state.getStringAttribute ("name", "New preset");

    if (auto* chain = state.getChildByName ("NeuralChain"))
    {
        const auto error = engine.loadFromXml (*chain);
        if (error.isNotEmpty())
            view->showMessage (error, 9000);
    }

    updateHeader();
}

//==============================================================================
// Presets

int MainComponent::compareState() const
{
    if (abStored != nullptr)
        return abOnSaved ? 3 : 2;
    return (engine.isDirty() || ! windows.empty()) && ! engine.isLoading() && library.exists (currentPreset) ? 1 : 0;
}

void MainComponent::toggleCompare()
{
    if (engine.isLoading())
    {
        view->showMessage ("The preset is still loading - try again in a moment.", 3000);
        return;
    }

    if (abStored == nullptr)
    {
        noteWindowEdits();
        if (! engine.isDirty() || ! library.exists (currentPreset))
        {
            view->showMessage ("A/B compares your edits with the saved preset - there are no unsaved edits.", 4000);
            return;
        }

        abStored = engine.createXml();
        String name;
        const auto error = library.load (engine, currentPreset, name);
        if (error.isNotEmpty())
        {
            engine.markDirtyAfterLoad();
            engine.loadFromXml (*abStored);
            abStored.reset();
            view->showMessage (error, 6000);
            return;
        }
        abOnSaved = true;
        view->showMessage ("B: the saved preset. Tap A/B again for your edits.", 3000);
    }
    else
    {
        auto current = engine.createXml();
        const bool toEdits = abOnSaved;
        if (toEdits)
            engine.markDirtyAfterLoad();
        engine.loadFromXml (*abStored);
        abStored = std::move (current);
        abOnSaved = ! abOnSaved;
        view->showMessage (toEdits ? "A: your edits" : "B: the saved preset", 2000);
    }
    updateHeader();
}

void MainComponent::editTags (int index)
{
    if (! library.exists (index))
    {
        view->showMessage ("Save a preset in this slot first - tags belong to a preset.", 4000);
        return;
    }

    const auto used = library.allTags();
    AppOverlay::askText (*view, "Tags of " + library.nameOf (index),
                         "Separate tags with commas, e.g. lead, clean, high gain"
                             + (used.isEmpty() ? String() : "  -  used so far: " + used.joinIntoString (", ")),
                         library.tagsOf (index).joinIntoString (", "),
                         [safe = SafePointer<MainComponent> (this), index] (const String& text)
    {
        if (safe == nullptr)
            return;
        if (! safe->library.setTags (index, PresetLibrary::parseTags (text)))
            safe->view->showMessage ("The tags could not be saved.", 4000);
        safe->view->refreshPresets();
    }, 120, true);
}

void MainComponent::rememberCurrent()
{
    AppSettings::get().setValue ("currentPreset", currentPreset);
    AppSettings::get().setValue ("currentPresetName", currentName);
}

void MainComponent::updateHeader()
{
    view->setPreset (PresetLibrary::locationText (currentPreset), currentName, engine.isDirty());
}

void MainComponent::keepEdits()
{
    const bool autoSave = (bool) AppSettings::get().getValue ("autoSaveOnSwitch", true);

    bool failed = false;

    // not while the saved version (B) is playing: the waiting edits (A) are the ones to keep
    if (abStored == nullptr || ! abOnSaved)
        noteWindowEdits();

    // A/B: while the saved version (B) is playing, the edits (A) wait off the engine - keep them like any edits
    if (abStored != nullptr)
    {
        if (abOnSaved && ! engine.isDirty() && autoSave)
            failed = ! library.saveXml (*abStored, currentPreset, currentName);
        abStored.reset();
        abOnSaved = false;
    }

    // unsaved edits are kept with the preset they belong to (like a hardware unit set to auto-save); a default chain
    // that is still being placed is not an edit
    if (autoSave && engine.isDirty() && ! engine.isLoading() && defaultChainBlocks == 0)
    {
        if (library.save (engine, currentPreset, currentName))
            Logger::writeToLog ("Saved edits of " + PresetLibrary::shortLocation (currentPreset) + " before switching");
        else
            failed = true;
    }

    if (failed)
    {
        // the change goes on (nobody wants to be stuck on a preset on stage); shown after its own messages
        const auto text = "The edits of " + PresetLibrary::shortLocation (currentPreset) + "  " + currentName
                              + " could not be saved (disk full?). The preset is as it was last saved.";
        Logger::writeToLog (text);
        MessageManager::callAsync ([safe = SafePointer<MainComponent> (this), text]
        {
            if (safe != nullptr)
                safe->view->showMessage (text, 12000);
        });
    }

    defaultChainBlocks = 0;
}

int MainComponent::slotForNewChain() const
{
    for (int i = 0; i < PresetLibrary::numPresets; ++i)
    {
        const int candidate = (currentPreset + i) % PresetLibrary::numPresets;
        if (! library.exists (candidate))
            return candidate;
    }
    return -1;
}

void MainComponent::loadPreset (int index)
{
    index = jlimit (0, PresetLibrary::numPresets - 1, index);

    keepEdits();

    String name;
    const auto result = library.load (engine, index, name);

    // not readable: stay on the preset that is still playing - its edits must not be saved over the other file
    if (result.isNotEmpty() && result != "empty")
    {
        view->showMessage (result, 8000);
        updateHeader();
        return;
    }

    currentPreset = index;

    if (result == "empty")
    {
        engine.clearChain();
        currentName = "New preset";
        ensureDefaultChain();
    }
    else
    {
        currentName = name;
    }

    Logger::writeToLog ("Preset " + PresetLibrary::shortLocation (index) + " " + currentName);
    rememberCurrent();
    updateHeader();
    view->refreshPresets();
    foot->setBrowseBank (PresetLibrary::bankOf (index));
    prepareNeighbours (index);
}

void MainComponent::prepareNeighbours (int index)
{
    std::vector<int> order;
    size_t most = 4;

    const bool inSetlist = foot != nullptr && foot->getMode() == FootController::Mode::setlist && foot->getShownSong() >= 0;
    if (inSetlist)
    {
        const int song = foot->getShownSong();
        // SETLIST: every preset of the song, so a change inside the song never waits for a plugin; then the next
        // song's first preset and the previous song's (PREV / NEXT SONG)
        for (int i = 0; i < Setlists::maxPresetsPerSong; ++i)
            order.push_back (setlists.getPreset (song, i));
        order.push_back (setlists.getPreset (song + 1, 0));
        order.push_back (setlists.getPreset (song - 1, 0));
        most = order.size();
    }
    else
    {
        order = { index + 1, index - 1 };
        const int bank = PresetLibrary::bankOf (index);
        for (int i = 0; i < PresetLibrary::perBank; ++i)
            order.push_back (bank * PresetLibrary::perBank + i);
    }

    std::vector<std::unique_ptr<XmlElement>> chains;
    std::set<int> seen { index };

    for (auto i : order)
    {
        if (i < 0 && inSetlist)   // no such song / preset
            continue;
        i = (i + PresetLibrary::numPresets) % PresetLibrary::numPresets;
        if (seen.insert (i).second && library.exists (i))
            if (auto xml = parseXML (library.fileFor (i)))
                chains.push_back (std::move (xml));
        if (chains.size() >= most)
            break;
    }

    // the presets you went back and forth between lately, too (their blocks may need instances the neighbours
    // do not - a second instance of one plugin, for example)
    for (auto i : recentPresets)
        if (seen.insert (i).second && library.exists (i))
            if (auto xml = parseXML (library.fileFor (i)))
                chains.push_back (std::move (xml));

    recentPresets.erase (std::remove (recentPresets.begin(), recentPresets.end(), index), recentPresets.end());
    recentPresets.insert (recentPresets.begin(), index);
    if (recentPresets.size() > 4)
        recentPresets.resize (4);

    engine.prepareInstancesFor (chains);
}

void MainComponent::stepPreset (int delta)
{
    loadPreset ((currentPreset + delta + PresetLibrary::numPresets) % PresetLibrary::numPresets);
}

void MainComponent::savePreset()
{
    savePresetAt (currentPreset);
}

void MainComponent::savePresetAt (int index)
{
    if (engine.isLoading())
    {
        view->showMessage ("The preset is still loading - try again in a moment.");
        return;
    }

    // overwriting another preset needs a yes
    if (index != currentPreset && library.exists (index) && ! confirmedOverwrite)
    {
        view->confirm ("Replace " + library.nameOf (index) + "?",
                       PresetLibrary::locationText (index) + " is overwritten with " + currentName + ".",
                       "REPLACE", true, [safe = SafePointer<MainComponent> (this), index]
        {
            if (safe == nullptr)
                return;
            safe->confirmedOverwrite = true;
            safe->savePresetAt (index);
            safe->confirmedOverwrite = false;
        });
        return;
    }

    const auto tags = library.tagsOf (currentPreset);
    const bool toOtherSlot = index != currentPreset;
    if (library.save (engine, index, currentName))
    {
        if (toOtherSlot)
            library.setTags (index, tags);
        abStored.reset();
        abOnSaved = false;
        currentPreset = index;
        engine.clearDirty();
        rememberCurrent();
        view->showMessage ("Saved " + PresetLibrary::shortLocation (index) + "  " + currentName, 3000);
        view->refreshPresets();
    }
    else
    {
        view->showMessage ("Could not save to " + library.fileFor (index).getFullPathName() + " (disk full?)", 8000);
    }

    updateHeader();
}

void MainComponent::deletePreset (int index)
{
    if (! library.exists (index))
    {
        view->showMessage (PresetLibrary::locationText (index) + " is empty", 3000);
        return;
    }

    view->confirm ("Delete " + library.nameOf (index) + "?",
                   PresetLibrary::locationText (index) + " will be empty. The file goes to the recycle bin, so it can be restored from there.",
                   "DELETE", true, [safe = SafePointer<MainComponent> (this), index]
    {
        if (safe == nullptr)
            return;
        if (safe->library.remove (index))
        {
            safe->view->showMessage ("Deleted preset " + PresetLibrary::shortLocation (index) + " (moved to the recycle bin)", 4000);
            Logger::writeToLog ("Preset " + PresetLibrary::shortLocation (index) + " deleted");

            // the loaded chain stays playing, but it does not count as edited: autosave would bring the deleted
            // preset back at the next preset change
            if (index == safe->currentPreset)
            {
                safe->abStored.reset();
                safe->abOnSaved = false;
                safe->discardEdits();
            }
        }
        else
        {
            safe->view->showMessage ("Could not delete " + safe->library.fileFor (index).getFullPathName(), 6000);
        }

        safe->view->refreshPresets();
        safe->foot->sendChangeMessage();   // pedal row redraws now, not on the next timer tick
        safe->updateHeader();
    });
}

void MainComponent::importPluginPreset (const PluginPresets::Entry& entry, const String& pluginName)
{
    // into the first empty slot after the current one, so no preset is overwritten
    int slot = -1;
    for (int i = 1; i <= PresetLibrary::numPresets && slot < 0; ++i)
    {
        const int candidate = (currentPreset + i) % PresetLibrary::numPresets;
        if (! library.exists (candidate) && candidate != currentPreset)
            slot = candidate;
    }

    if (slot < 0)
    {
        view->showMessage ("All 128 preset slots are used - delete one first (PRESETS, DELETE)", 6000);
        return;
    }

    const auto shortName = ModuleTypes::shortPluginName (pluginName);
    view->confirm ("Load " + entry.name + "?",
                   "NeuralChain builds a chain from this " + shortName + " preset - one block for every pedal that is on, "
                   "the amp, cab and EQ, with the preset's gate, transpose, doubler and its input / output level as the "
                   "chain's input and master level - and saves it to "
                   + PresetLibrary::locationText (slot) + ". Your current preset is not changed.",
                   "LOAD", false, [safe = SafePointer<MainComponent> (this), entry, pluginName, slot]
    {
        if (safe == nullptr)
            return;

        auto& self = *safe;
        self.keepEdits();

        const auto error = self.engine.importPluginPreset (entry.file, self.catalog.forPlugin (pluginName));
        if (error.isNotEmpty())
        {
            self.view->showMessage (error, 8000);
            return;
        }

        self.currentPreset = slot;
        self.currentName = entry.name;
        self.saveWhenLoaded = true;
        self.rememberCurrent();
        self.updateHeader();
        self.view->closeOverlays();
        self.foot->setBrowseBank (PresetLibrary::bankOf (slot));
        self.view->showMessage (entry.name + " (" + ModuleTypes::shortPluginName (pluginName) + ") - saved to "
                                + PresetLibrary::shortLocation (slot) + " when loaded", 6000);
    });
}

void MainComponent::renamePreset()
{
    AppOverlay::askText (*view, "Rename preset", PresetLibrary::locationText (currentPreset), currentName,
                         [safe = SafePointer<MainComponent> (this)] (const String& n)
    {
        if (safe == nullptr || n.isEmpty())
            return;
        safe->currentName = n;
        safe->engine.markDirty();
        safe->updateHeader();
    }, 60);
}

void MainComponent::newPreset()
{
    // never on top of a saved preset: autosave would overwrite it at the next preset change
    const int slot = slotForNewChain();
    if (slot < 0)
    {
        view->showMessage ("All 128 preset slots are used - delete one first (PRESETS, DELETE)", 6000);
        return;
    }

    noteWindowEdits();
    if (engine.isDirty() && defaultChainBlocks == 0)
    {
        view->confirm ("Start an empty preset?", "The unsaved changes of " + currentName + " are lost (save first with Ctrl+S or the menu).",
                       "DISCARD CHANGES", true, [safe = SafePointer<MainComponent> (this)]
        {
            if (safe != nullptr)
            {
                safe->discardEdits();
                safe->newPreset();
            }
        });
        return;
    }

    keepEdits();   // A/B on the saved side: the edits that wait off the engine
    saveWhenLoaded = false;
    engine.clearChain();
    engine.setMetronomeInPreset (false);   // a new preset starts on the global metronome settings
    engine.clearDirty();                   // (which counts as an edit)
    currentPreset = slot;
    currentName = "New preset";
    ensureDefaultChain();
    rememberCurrent();
    updateHeader();
    view->refreshPresets();
    foot->setBrowseBank (PresetLibrary::bankOf (slot));
    view->showMessage ("New preset in " + PresetLibrary::shortLocation (slot), 3000);
}

void MainComponent::importChain()
{
    chooser = std::make_unique<FileChooser> ("Import a chain or preset", AppSettings::get().getLastChainDir(), "*" + ChainFile::extension);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f == File())
            return;

        AppSettings::get().setLastChainDir (f.getParentDirectory());

        // into an empty slot, like a plugin preset: the current preset is not replaced
        const int slot = slotForNewChain();
        if (slot < 0)
        {
            view->showMessage ("All 128 preset slots are used - delete one first (PRESETS, DELETE)", 6000);
            return;
        }

        keepEdits();
        const auto error = ChainFile::load (engine, f);
        if (error.isNotEmpty())
        {
            view->showMessage (error, 9000);
            return;
        }

        if (auto xml = parseXML (f))
            currentName = xml->getStringAttribute ("name", f.getFileNameWithoutExtension());
        if (engine.isLoading())
            engine.markDirtyAfterLoad();   // the end of the load would clear a plain markDirty
        else
            engine.markDirty();
        saveWhenLoaded = false;
        currentPreset = slot;
        rememberCurrent();
        updateHeader();
        view->refreshPresets();
        foot->setBrowseBank (PresetLibrary::bankOf (slot));
        view->showMessage ("Imported into " + PresetLibrary::shortLocation (currentPreset) + " - save to keep it", 5000);
    });
}

void MainComponent::exportChain()
{
    chooser = std::make_unique<FileChooser> ("Export preset", AppSettings::get().getLastChainDir().getChildFile (File::createLegalFileName (currentName)),
                                             "*" + ChainFile::extension);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == File())
            return;

        AppSettings::get().setLastChainDir (f.getParentDirectory());
        auto xml = engine.createXml();
        xml->setAttribute ("name", currentName);
        if (ChainFile::writeXml (*xml, f.withFileExtension (ChainFile::extension)))
            view->showMessage ("Exported " + f.getFileName(), 3000);
        else
            view->showMessage ("Could not write " + f.withFileExtension (ChainFile::extension).getFullPathName() + " (disk full?)", 8000);
    });
}

void MainComponent::exportSession()
{
    const auto name = "NeuralChain " + Time::getCurrentTime().formatted ("%Y-%m-%d") + SessionFile::extension;
    chooser = std::make_unique<FileChooser> ("Export the whole session (presets, setlists, settings, captures)",
                                             AppSettings::get().getLastChainDir().getChildFile (name), "*" + SessionFile::extension);
    chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::warnAboutOverwriting,
                          [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f == File())
            return;

        AppSettings::get().setLastChainDir (f.getParentDirectory());

        // the chain as it is now, so the other computer starts where this one is
        if (! engine.isLoading())
            ChainFile::autosave (engine);
        rememberCurrent();

        const auto r = SessionFile::exportTo (f.withFileExtension (SessionFile::extension));
        Logger::writeToLog (r.error.isNotEmpty() ? "Session export failed: " + r.error : "Session exported: " + r.summary);
        view->showMessage (r.error.isNotEmpty() ? r.error
                                                : "Session exported (" + r.summary + "): " + f.withFileExtension (SessionFile::extension).getFileName()
                                                    + " - copy it to the other computer and use Import session there", 12000);
    });
}

void MainComponent::importSession()
{
    chooser = std::make_unique<FileChooser> ("Import a session", AppSettings::get().getLastChainDir(), "*" + SessionFile::extension);
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f == File())
            return;

        AppSettings::get().setLastChainDir (f.getParentDirectory());
        const auto r = SessionFile::inspect (f);
        if (r.error.isNotEmpty())
        {
            view->showMessage (r.error, 9000);
            return;
        }

        view->confirm ("Import session?",
                       r.summary + ".\n\nIt REPLACES all presets, the setlists and the settings here (they are backed up first). "
                       "NeuralChain quits now; start it again to load the session.",
                       "QUIT AND IMPORT", true,
                       [safe = SafePointer<MainComponent> (this), f]
        {
            const auto staged = SessionFile::stageImport (f);
            if (staged.error.isNotEmpty())
            {
                if (safe != nullptr)
                    safe->view->showMessage (staged.error, 9000);
                return;
            }

            Logger::writeToLog ("Session staged for the next start: " + staged.summary);
            JUCEApplication::getInstance()->systemRequestedQuit();
        });
    });
}

void MainComponent::showSetlists()
{
    auto box = std::make_unique<SetlistBox> (setlists);
    box->getCurrentPreset = [this] { return currentPreset; };
    box->getPresetName = [this] (int i) { return ! library.exists (i) ? String() : (i == currentPreset ? currentName : library.nameOf (i)); };
    box->onPlay = [this] (int song, int index)
    {
        // like the SETLIST footswitches: the song becomes the current one and the preset loads
        const int slot = setlists.getPreset (song, index);
        if (slot < 0)
            return;
        setlists.setPosition (song);
        loadPreset (slot);
    };
    box->onGetReady = [this] { getReady(); };
    box->getReadyStatus = [this]
    {
        SetlistBox::ReadyStatus s;
        const auto e = engine.getGigStatus();
        s.stale = gigCheckedFor != gigSignature();
        s.busy = e.busy;
        s.loaded = e.loaded;
        s.needed = e.needed;
        s.numPresets = gigPresets;
        s.problems = gigProblems;
        for (auto& f : e.failed)
            s.problems.add (f + " could not be loaded");
        return s;
    };
    AppOverlay::show (*view, std::move (box), "SETLISTS");
}

String MainComponent::gigSignature() const
{
    String s = String (setlists.getActiveIndex()) + ":";
    for (int song = 0; song < setlists.getNumSongs(); ++song)
    {
        for (int i = 0; i < Setlists::maxPresetsPerSong; ++i)
            s << setlists.getPreset (song, i) << ",";
        s << ";";
    }
    return s;
}

void MainComponent::getReady()
{
    // the files are checked: edits of the loaded preset that are not saved yet do not count
    gigCheckedFor = gigSignature();
    gigProblems.clear();
    gigPresets = 0;

    std::vector<std::unique_ptr<XmlElement>> chains;
    std::set<int> seen;

    for (int song = 0; song < setlists.getNumSongs(); ++song)
    {
        const auto* s = setlists.getSong (song);
        if (s == nullptr)
            continue;

        const auto songText = "Song " + String (song + 1) + (s->name.isNotEmpty() ? " (" + s->name + ")" : String());
        if (s->presets.empty())
            gigProblems.add (songText + " has no presets");

        for (const int slot : s->presets)
        {
            if (! library.exists (slot))
            {
                gigProblems.add (songText + ": preset " + PresetLibrary::shortLocation (slot) + " is empty");
                continue;
            }
            if (! seen.insert (slot).second)
                continue;

            ++gigPresets;
            const auto presetText = PresetLibrary::shortLocation (slot) + " " + library.nameOf (slot);
            auto xml = parseXML (library.fileFor (slot));
            if (xml == nullptr || ! xml->hasTagName ("NeuralChain"))
            {
                gigProblems.add (presetText + ": the file cannot be read");
                continue;
            }

            for (auto& missing : engine.findMissing (*xml))
                gigProblems.add (presetText + ": " + missing);
            chains.push_back (std::move (xml));
        }
    }

    Logger::writeToLog ("Get ready: " + String (gigPresets) + " presets checked, " + String (gigProblems.size()) + " problems");
    for (auto& p : gigProblems)
        Logger::writeToLog ("  " + p);

    engine.prepareGig (chains);
    gigAnnounce = true;
}

void MainComponent::updateAlerts()
{
    if (gigAnnounce)
        if (const auto gig = engine.getGigStatus(); ! gig.busy)
        {
            gigAnnounce = false;
            const int problems = gigProblems.size() + gig.failed.size();
            for (auto& f : gig.failed)
                Logger::writeToLog ("Get ready: " + f + " could not be loaded");
            if (gigPresets > 0 || problems > 0)
                view->showMessage (problems == 0 && gig.loaded >= gig.needed
                                       ? "Ready to play: every plugin of the setlist is loaded."
                                       : String ("The setlist is not ready - see Setlists > GET READY."), 8000);
        }

    if (pluginMode)
        return;   // the DAW owns the audio and MIDI devices

    StringArray alerts;
    for (auto& name : foot->getLostInputs())
        alerts.add (name + " disconnected");

    // no device, one that stands still (the tempo grid moves on with every audio block), or JACK without an output
    auto* dev = deviceManager.getCurrentAudioDevice();
    const double ppq = Tempo::get().getPpq();
    const bool runs = dev != nullptr && dev->isPlaying() && ppq != lastPpq
                      && ! (dev->getTypeName() == "JACK" && dev->getActiveOutputChannels().isZero());
    lastPpq = ppq;
    if (runs)
    {
        hadAudio = true;
        secondsWithoutAudio = 0;
    }
    else
    {
        ++secondsWithoutAudio;
    }

    // the interface vanished and JUCE opened another device (the PC's own speakers, say). A device that is still
    // there was changed by the user.
    if (dev != nullptr && dev->getName() != audioName)
    {
        bool vanished = false;
        for (auto* type : deviceManager.getAvailableDeviceTypes())
            if (audioName.isNotEmpty() && type->getTypeName() == audioType)
                vanished = ! type->getDeviceNames (false).contains (audioName) && ! type->getDeviceNames (true).contains (audioName);

        if (dev->getName() == replacedAudio || ! vanished)
            replacedAudio = {};
        else if (replacedAudio.isEmpty())
            replacedAudio = audioName;

        audioName = dev->getName();
        audioType = dev->getTypeName();
    }

    if (hadAudio && secondsWithoutAudio >= 3)
        alerts.add ("No sound: the audio device stopped - check the interface, then menu > AUDIO");
    else if (replacedAudio.isNotEmpty())
        alerts.add (replacedAudio + " disconnected - playing through " + audioName);

    view->setAlert (alerts.joinIntoString ("  /  "));
}

void MainComponent::showMenu()
{
    using Item = MainMenuPanel::Item;
    const bool autoSave = (bool) AppSettings::get().getValue ("autoSaveOnSwitch", true);
    auto row = [] (int id, const String& t, const String& hint = {}, bool enabled = true)
    {
        Item i; i.id = id; i.text = t; i.hint = hint; i.enabled = enabled; return i;
    };
    auto sw = [] (int id, const String& t, std::function<bool()> on)
    {
        Item i; i.id = id; i.text = t; i.isOn = std::move (on); return i;
    };
    auto tile = [] (int id, const String& t, bool enabled = true)
    {
        Item i; i.id = id; i.text = t; i.half = true; i.enabled = enabled; return i;
    };
    auto caption = [] (const String& t)
    {
        Item i; i.text = t; i.isHeader = true; return i;
    };

    const auto bpm = Tempo::get().getBpm();
    const String bpmText = String (bpm, bpm == std::round (bpm) ? 0 : 1) + " BPM";

    // three columns of short labels in groups (caption + divider): what you do to this preset, what you play with,
    // how NeuralChain is set up
    MainMenuPanel::Column preset, play, setup;
    preset.header = "PRESET  " + PresetLibrary::locationText (currentPreset);
    preset.items = {
        tile (1, "Save"), tile (2, "Rename"),
        tile (3, "Save as ..."), tile (4, "New"),
        tile (5, "Revert", library.exists (currentPreset) && (engine.isDirty() || ! windows.empty())),
        tile (20, abStored != nullptr ? String (abOnSaved ? "A/B: edits" : "A/B: saved") : String ("A/B compare"), compareState() > 0),
        caption ("IMPORT"),
        row (14, "From a plugin preset"),
        tile (6, "Import .nchain"), tile (7, "Export .nchain"),
        caption ("CHAIN"),
        row (8, "Remove INPUT 2", {}, engine.isPathEnabled (1)) };
    if (! pluginMode)
    {
        // everything at once, to move it to another computer
        preset.items.push_back (caption ("SESSION (ALL PRESETS + SETTINGS)"));
        preset.items.push_back (tile (30, "Export session"));
        preset.items.push_back (tile (31, "Import session"));
    }

    play.header = "PLAY";
    play.items = {
        row (9, "Tuner", "T"),
        row (19, "Stage view", "S"),
        row (22, "Setlists"),
        caption ("TEMPO"),
        row (10, Metronome::get().isRunning() ? "Stop click" : "Start click", bpmText),
        row (15, "Click settings"),
        caption ("LOOPER"),
        row (16, "Looper & recording"),
        row (21, "Jam to a saved loop"),
        caption ("SOUND"),
        row (25, "Gate & transpose") };

    setup.header = "SETUP";
    setup.items = { tile (26, "PRESETS"), tile (27, "PLUGINS"), tile (28, "MIDI"), tile (29, "AUDIO"),
                    caption ("SOUND"),
                    sw (23, "Cabs off (real cab)", [this] { return engine.areCabsOff(); }),
                    caption ("PLUGINS"),
                    sw (18, "Keep one of each", [] { return (bool) AppSettings::get().getValue ("keepOneOfEach", true); }) };
    if (! pluginMode)
        setup.items.push_back (sw (17, "Separate processes", [] { return (bool) AppSettings::get().getValue ("outOfProcess", false); }));
    setup.items.push_back (caption ("APP"));
    setup.items.push_back (sw (24, "Touch mode (no pointer)", [this] { return touchForced; }));
    setup.items.push_back (sw (11, "Autosave on preset change", [] { return (bool) AppSettings::get().getValue ("autoSaveOnSwitch", true); }));
    setup.items.push_back (tile (13, "Logs"));
   #if ! JUCE_LINUX
    setup.items.push_back (tile (12, "Full screen"));
   #endif
    juce::ignoreUnused (autoSave);

    auto handle = [safe = SafePointer<MainComponent> (this)] (int r)
    {
        if (safe == nullptr)
            return;

        switch (r)
        {
            case 1:  safe->savePreset(); break;
            case 2:  safe->renamePreset(); break;
            case 3:  safe->view->toggleDrawer (AppView::presetsDrawer); break;
            case 4:  safe->newPreset(); break;
            case 5:  safe->abStored.reset(); safe->abOnSaved = false; safe->discardEdits(); safe->loadPreset (safe->currentPreset); break;
            case 6:  safe->importChain(); break;
            case 7:  safe->exportChain(); break;
            case 8:  safe->engine.setPath2Enabled (false); break;
            case 9:  safe->view->toggleTuner(); break;
            case 19: safe->view->toggleStageView(); break;
            case 20: safe->toggleCompare(); break;
            case 10: Metronome::get().toggle(); break;
            case 11: AppSettings::get().setValue ("autoSaveOnSwitch", ! (bool) AppSettings::get().getValue ("autoSaveOnSwitch", true)); break;
            case 12: safe->toggleFullscreen(); break;
            case 13: safe->openCrashFolder(); break;
            case 14: safe->view->showPluginPresets(); break;
            case 15: safe->view->openMetronome(); break;
            case 16: safe->view->openLooper(); break;
            case 21: safe->view->showLoops(); break;
            case 22: safe->showSetlists(); break;
            case 30: safe->exportSession(); break;
            case 31: safe->importSession(); break;
            case 25: safe->view->toggleDrawer (AppView::gateDrawer); break;
            case 26: safe->view->toggleDrawer (AppView::presetsDrawer); break;
            case 27: safe->view->toggleDrawer (AppView::pluginsDrawer); break;
            case 28: safe->view->toggleDrawer (AppView::midiDrawer); break;
            case 29: safe->view->toggleDrawer (AppView::audioDrawer); break;
            case 23:
            {
                const bool off = ! safe->engine.areCabsOff();
                safe->engine.setCabsOff (off);
                AppSettings::get().setValue ("cabsOff", off);
                safe->view->showMessage (off ? "Cabs off: every cab block is off, in every preset (presets are not changed)."
                                             : "Cabs back on, as each preset has them.", 6000);
                break;
            }
            case 24: safe->setTouchForced (! safe->touchForced); break;
            case 18:
                AppSettings::get().setValue ("keepOneOfEach", ! (bool) AppSettings::get().getValue ("keepOneOfEach", true));
                safe->updateWarmPlugins();
                break;
            case 17:
            {
                const bool on = ! (bool) AppSettings::get().getValue ("outOfProcess", false);
                AppSettings::get().setValue ("outOfProcess", on);
                AppSettings::get().save();
                safe->view->showMessage (on ? "Plugins will run in separate processes after restarting NeuralChain (experimental)."
                                            : "Plugins will run inside NeuralChain again after restarting.", 9000);
                break;
            }
            default: break;
        }
    };

    // switches flip in place; everything else closes the menu first
    view->showMenuPanel ({ preset, play, setup }, handle, handle);
}

//==============================================================================
void MainComponent::togglePluginWindow (SlotProcessor* block)
{
    if (block == nullptr || block->getInner() == nullptr)
        return;

    // a shared instance has one window, owned by the block that holds the plugin
    auto* slot = block->isGuest() && block->getHost() != nullptr ? block->getHost() : block;

    auto refreshGroup = [] (SlotProcessor* s)
    {
        s->refreshModel();
        for (auto* g : s->getGuests())
            g->refreshModel();
    };

    if (auto it = windows.find (slot); it != windows.end())
    {
        windows.erase (it);
        refreshGroup (slot);   // the user may have changed things in the plugin's own window
        engine.markDirty();
        return;
    }

    if (! slot->getInner()->hasEditor())
        return;

    auto* editor = slot->getInner()->createEditorIfNeeded();
    if (editor == nullptr)
        return;

    windows[slot] = std::make_unique<PluginWindow> (editor, slot->getDescription().name + "  -  " + slot->getSpec().title(),
        [safe = SafePointer<MainComponent> (this), slot, refreshGroup]
        {
            MessageManager::callAsync ([safe, slot, refreshGroup]
            {
                if (safe == nullptr || ! safe->engine.contains (slot))
                    return;   // the block was removed meanwhile

                safe->windows.erase (slot);
                refreshGroup (slot);   // the user may have changed things in the plugin's own window
                safe->engine.markDirty();
            });
        });
}

void MainComponent::noteWindowEdits()
{
    if (windows.empty() || engine.isLoading())
        return;

    for (auto& w : windows)
    {
        w.first->refreshModel();
        for (auto* g : w.first->getGuests())
            g->refreshModel();
    }
    engine.markDirty();
}

void MainComponent::discardEdits()
{
    windows.clear();
    engine.clearDirty();
}

void MainComponent::updateStatus()
{
    String text;
    bool warn = false;

    if (auto* dev = deviceManager.getCurrentAudioDevice())
    {
        const double sr = jmax (1.0, dev->getCurrentSampleRate());
        const double latencyMs = 1000.0 * (dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples()
                                           + engine.getTotalLatencySamples()) / sr;
        const double cpu = deviceManager.getCpuUsage() * 100.0;
        const int xruns = deviceManager.getXRunCount();

        text << dev->getName() << "   " << String (sr / 1000.0, 1) << " kHz / " << dev->getCurrentBufferSizeSamples()
             << "   latency ~" << String (latencyMs, 1) << " ms   CPU " << String (cpu, 0) << "%   dropouts " << xruns;

        if (engine.isLoading())   text = "Loading modules ...   " + text;
        if (scanner.isScanning()) text = scanner.getStatusText() + "   " + text;
        warn = cpu > 80.0;
    }
    else
    {
        text = "No audio device - open AUDIO";
        warn = true;
    }

    view->setStatus (text, warn);
}

void MainComponent::heartbeat (bool writeToDisk)
{
    String s;
    const int xruns = deviceManager.getXRunCount();
    const double cpu = deviceManager.getCpuUsage() * 100.0;

    s << "time: " << Time::getCurrentTime().toString (true, true, true, true) << "\n"
      << "uptime: " << String ((Time::getMillisecondCounter() - startTimeMs) / 1000) << " s\n";

    if (auto* dev = deviceManager.getCurrentAudioDevice())
        s << "device: " << dev->getName() << " (" << dev->getTypeName() << ") " << String (dev->getCurrentSampleRate())
          << " Hz, buffer " << dev->getCurrentBufferSizeSamples() << ", device-reported dropouts " << dev->getXRunCount() << "\n";
    else
        s << "device: none\n";

    s << "dropouts+overloads total: " << xruns << "   audio CPU: " << String (cpu, 1) << " %\n"
      << "process: " << String (CrashHandler::processStats()) << "\n"
      << "plugin scan: " << (scanner.isScanning() ? "RUNNING (" + scanner.getStatusText() + ")" : String ("idle")) << "\n"
      << "transpose: " << engine.getTranspose() << ", gate " << (engine.getInput().isGateEnabled() ? "on" : "off") << "\n";

    s << "preset: " << PresetLibrary::shortLocation (currentPreset) << " " << currentName << ", scene " << engine.getCurrentScene() + 1
      << ", footswitch mode " << FootController::modeName (foot->getMode()) << ", tempo " << Tempo::get().getBpm() << "\n";

    for (auto* slot : engine.getAllInOrder())
    {
        const auto pos = engine.positionOf (slot);
        s << "block path " << pos->path + 1 << " row " << pos->row + 1 << " slot " << pos->col + 1 << ": "
          << ModuleTypes::roleName (slot->getSpec().role) << " " << slot->getSpec().title()
          << " | " << slot->getDescription().name << " | " << (slot->isPlaceholder() ? "NOT LOADED" : (slot->isEngaged() ? "on" : "off"))
          << " | cpu " << String (slot->getCpuLoad() * 100.0f, 1) << " % | latency " << slot->getLatencySamples() << "\n";
    }

    CrashHandler::setHeartbeat (s.toStdString());

    if (writeToDisk)
    {
        SessionMonitor::writeHeartbeat (s);
        if (CrashHandler::reassert())
            Logger::writeToLog ("A plugin replaced the process crash filter - restored ours");
    }

    if (xruns > lastLoggedXruns)
        Logger::writeToLog ("Dropouts: +" + String (xruns - lastLoggedXruns) + " (total " + String (xruns) + "), audio CPU "
                            + String (cpu, 0) + " %, plugin CPU " + String (engine.getTotalPluginCpu() * 100.0f, 0) + " %, "
                            + CrashHandler::processStats());

    lastLoggedXruns = xruns;
}

void MainComponent::openCrashFolder()
{
    if (ModifierKeys::currentModifiers.isShiftDown() && ModifierKeys::currentModifiers.isCtrlDown()
        && ModifierKeys::currentModifiers.isAltDown())
    {
        Logger::writeToLog ("Simulating a crash (Ctrl+Alt+Shift)");
        CrashHandler::simulateCrash();
        return;
    }

    auto dir = AppSettings::get().getCrashDir();
    dir.createDirectory();
    dir.startAsProcess();
}

void MainComponent::preferAsioOnFirstRun()
{
    for (auto* type : deviceManager.getAvailableDeviceTypes())
    {
        if (type->getTypeName() != "ASIO")
            continue;

        type->scanForDevices();

        if (type->getDeviceNames().size() > 0)
        {
            const auto previous = deviceManager.getCurrentAudioDeviceType();
            deviceManager.setCurrentAudioDeviceType ("ASIO", true);

            if (deviceManager.getCurrentAudioDevice() == nullptr)
                deviceManager.setCurrentAudioDeviceType (previous, true);
        }

        break;
    }
}

void MainComponent::toggleFullscreen()
{
    if (pluginMode)
        return;   // the DAW owns the plugin window

#if JUCE_LINUX
    return;       // Linux (Steam Deck): always full screen
#endif

    auto& desktop = Desktop::getInstance();

    if (desktop.getKioskModeComponent() != nullptr)
        desktop.setKioskModeComponent (nullptr, false);
    else if (auto* top = getTopLevelComponent())
        desktop.setKioskModeComponent (top, false);

    grabKeyboardFocus();
}

void MainComponent::rebuildCatalog()
{
    catalog.rebuild (knownList, [this] (const String& file) { return scanner.getProfileFileFor (file); });
    Logger::writeToLog ("Module catalog: " + String (catalog.getNumPlugins()) + " plugins, "
                        + String ((int) catalog.forRole (ModuleRole::amp).size()) + " amps, "
                        + String ((int) catalog.forRole (ModuleRole::pre).size()) + " pre FX, "
                        + String ((int) catalog.forRole (ModuleRole::post).size()) + " post FX");
    updateWarmPlugins();
}

void MainComponent::updateWarmPlugins()
{
    // one spare instance of every Neural DSP plugin stays loaded: no preset waits for a plugin's first instance
    // (costs memory; loaded in the background after the first preset)
    std::vector<ModuleSpec> warm;
    if ((bool) AppSettings::get().getValue ("keepOneOfEach", true))
    {
        StringArray seen;
        for (auto role : { ModuleRole::amp, ModuleRole::cab, ModuleRole::eq, ModuleRole::pre, ModuleRole::post })
            for (auto& e : catalog.forRole (role))
                if (! e.spec.isNative() && ! seen.contains (e.spec.plugin.fileOrIdentifier))
                {
                    seen.add (e.spec.plugin.fileOrIdentifier);
                    warm.push_back (e.spec);
                }
    }

    // after the start-up preset, so it is not slowed down
    Timer::callAfterDelay (warm.empty() ? 0 : 4000, [safe = SafePointer<MainComponent> (this), warm]
    {
        if (safe != nullptr)
            safe->engine.setWarmPlugins (warm);
    });
}


void MainComponent::adviseBufferSize()
{
    // a tiny buffer is the most common cause of dropouts (a session at 8 samples logged 129,000 of them)
    auto* dev = deviceManager.getCurrentAudioDevice();
    if (dev == nullptr || view == nullptr)
        return;

    const int size = dev->getCurrentBufferSizeSamples();
    if (size >= 64 || size == lastAdvisedBuffer)
        return;

    lastAdvisedBuffer = size;
    const double ms = 1000.0 * size / jmax (1.0, dev->getCurrentSampleRate());
    view->showMessage ("Audio buffer " + String (size) + " samples (" + String (ms, 2) + " ms) - below 64, amp plugins "
                       "drop out. 128 or 256 is safer (AUDIO > audio device).", 12000);
    Logger::writeToLog ("Buffer advisor: " + String (size) + " samples is below 64");
}

void MainComponent::setTouchForced (bool on, bool tell)
{
    // Steam Input turns touches into mouse events, which leaves a pointer on the screen. Touch controls on: no pointer
    // over the app (taps, swipes and long presses work the same either way; GRID / GEAR stands in for the pinch).
    touchForced = on;
    setMouseCursor (on ? MouseCursor::NoCursor : MouseCursor::NormalCursor);
    Desktop::getInstance().getMainMouseSource().forceMouseCursorUpdate();
    if (tell)   // chosen in the app: remembered (--touch at launch is for that run only)
        AppSettings::get().setValue ("touchForced", on);

    if (tell && view != nullptr)
        view->showMessage (on ? "Touch controls on: no mouse pointer (Ctrl+T or the menu to turn off)."
                              : "Touch controls off: mouse pointer back.", 5000);
}

void MainComponent::movePreset (int from, int to)
{
    const bool replacesLoaded = to == currentPreset && library.exists (to);
    const auto name = library.nameOf (from);

    if (! library.move (from, to))
    {
        view->showMessage ("Could not move " + PresetLibrary::shortLocation (from) + " to " + PresetLibrary::shortLocation (to), 6000);
        return;
    }

    Logger::writeToLog ("Preset " + PresetLibrary::shortLocation (from) + " moved to " + PresetLibrary::shortLocation (to));
    setlists.presetMoved (from, to);

    if (currentPreset == from)
    {
        currentPreset = to;   // the loaded preset moved with it
        rememberCurrent();
        updateHeader();
    }
    else if (replacesLoaded)
    {
        discardEdits();   // the loaded preset was replaced: never save its edits over the one moved in
        loadPreset (to);
    }

    view->refreshPresets();
    foot->sendChangeMessage();
    view->showMessage (name + " moved to " + PresetLibrary::locationText (to), 4000);
}
