#include "Control/FootController.h"
#include "Audio/Looper.h"
#include "Audio/Recorder.h"
#include "Audio/Tempo.h"
#include "Presets/PresetLibrary.h"
#include "Settings/AppSettings.h"

FootController::FootController (AudioDeviceManager& dm, ChainEngine& e)
    : deviceManager (dm), engine (e)
{
    loadConfig();
    mode = (Mode) jlimit (0, numModes - 1, (int) AppSettings::get().getValue ("footMode", 0));
    deviceManager.addMidiInputDeviceCallback ({}, this);
    refreshInputs();
    knownInputs = MidiInput::getAvailableDevices();
    deviceListConnection = MidiDeviceListConnection::make ([this] { devicesChanged = true; triggerAsyncUpdate(); });
    startTimer (40);
}

FootController::~FootController()
{
    stopTimer();
    deviceListConnection.reset();
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    cancelPendingUpdate();
}

//==============================================================================
void FootController::loadConfig()
{
    auto& s = AppSettings::get();
    config.channel = (int) s.getValue ("midiChannel", 0);
    ccsFromSettings = (bool) s.getValue ("midiSwitchCCsSet", false);
    for (int i = 0; i < numSwitches; ++i)
        config.ccs[(size_t) i] = (int) s.getValue ("midiSwitchCC" + String (i + 1), i);
    config.toggleSwitches = (bool) s.getValue ("midiToggleSwitches", false);
    config.holdMs = (int) s.getValue ("midiHoldMs", 600);
    config.programChangeLoadsPreset = (bool) s.getValue ("midiPcLoadsPreset", true);
    config.clockSetsTempo = (bool) s.getValue ("midiClockTempo", true);
}

void FootController::saveConfig()
{
    auto& s = AppSettings::get();
    s.setValue ("midiChannel", config.channel);
    for (int i = 0; i < numSwitches; ++i)
        s.setValue ("midiSwitchCC" + String (i + 1), config.ccs[(size_t) i]);
    s.setValue ("midiSwitchCCsSet", ccsFromSettings);
    s.setValue ("midiToggleSwitches", config.toggleSwitches);
    s.setValue ("midiHoldMs", config.holdMs);
    s.setValue ("midiPcLoadsPreset", config.programChangeLoadsPreset);
    s.setValue ("midiClockTempo", config.clockSetsTempo);
    s.save();
    sendChangeMessage();
}

StringArray FootController::getInputNames() const
{
    StringArray names;
    for (auto& d : MidiInput::getAvailableDevices())
        names.add (d.name);
    return names;
}

bool FootController::isInputEnabled (const String& name) const
{
    for (auto& d : MidiInput::getAvailableDevices())
        if (d.name == name)
            return deviceManager.isMidiInputDeviceEnabled (d.identifier);
    return false;
}

void FootController::setInputEnabled (const String& name, bool on)
{
    for (auto& d : MidiInput::getAvailableDevices())
        if (d.name == name)
            deviceManager.setMidiInputDeviceEnabled (d.identifier, on);

    StringArray enabled;
    for (auto& d : MidiInput::getAvailableDevices())
        if (deviceManager.isMidiInputDeviceEnabled (d.identifier))
            enabled.add (d.name);

    AppSettings::get().setValue ("midiInputs", enabled.joinIntoString ("\n"));
    AppSettings::get().save();
    sendChangeMessage();
}

void FootController::refreshInputs()
{
    const auto wanted = StringArray::fromLines (AppSettings::get().getValue ("midiInputs", String()).toString());

    for (auto& d : MidiInput::getAvailableDevices())
    {
        const bool liveLogic = d.name.containsIgnoreCase ("Live Logic");
        if ((liveLogic || wanted.contains (d.name)) && ! deviceManager.isMidiInputDeviceEnabled (d.identifier))
        {
            deviceManager.setMidiInputDeviceEnabled (d.identifier, true);
            Logger::writeToLog ("MIDI input enabled: " + d.name);
        }
    }
}

void FootController::inputDevicesChanged()
{
    const auto now = MidiInput::getAvailableDevices();

    // an unplugged input stays "enabled" in JUCE although its connection is gone, and would never be opened again
    // when it comes back under the same name: close it now
    const auto wanted = StringArray::fromLines (AppSettings::get().getValue ("midiInputs", String()).toString());
    for (auto& old : knownInputs)
    {
        if (now.contains (old))
            continue;

        const bool enabled = deviceManager.isMidiInputDeviceEnabled (old.identifier);
        if (enabled)
            deviceManager.setMidiInputDeviceEnabled (old.identifier, false);

        if (enabled || wanted.contains (old.name) || old.name.containsIgnoreCase ("Live Logic"))
        {
            lostInputs.addIfNotAlreadyThere (old.name);
            Logger::writeToLog ("MIDI input disconnected: " + old.name);
        }
    }

    knownInputs = now;
    refreshInputs();

    for (auto& d : now)
        if (lostInputs.contains (d.name))
        {
            lostInputs.removeString (d.name);
            Logger::writeToLog ("MIDI input connected again: " + d.name);
            if (onMessage)
                onMessage (d.name + " is connected again");
        }
    sendChangeMessage();
}

bool FootController::hasLiveLogic() const
{
    for (auto& d : MidiInput::getAvailableDevices())
        if (d.name.containsIgnoreCase ("Live Logic"))
            return true;
    return false;
}

String FootController::getLastMessageText() const
{
    const ScopedLock sl (lock);
    return lastMessage;
}

//==============================================================================
void FootController::handleIncomingMidiMessage (MidiInput* source, const MidiMessage& m)
{
    if (m.isMidiClock())
    {
        if (config.clockSetsTempo)
            Tempo::get().clockTick (Time::getMillisecondCounterHiRes());
        return;
    }

    if (m.isActiveSense() || m.isMidiStart() || m.isMidiStop() || m.isMidiContinue())
        return;

    {
        const ScopedLock sl (lock);
        auto stamped = m;   // when it arrived: the looper times its loop from this, not from the message thread
        stamped.setTimeStamp (Time::getMillisecondCounterHiRes());
        queue.push_back (stamped);
        lastMessage = (source != nullptr ? source->getName() + ":  " : String()) + m.getDescription();
    }
    triggerAsyncUpdate();
}

void FootController::handleHostMidi (const MidiMessage& m)
{
    if (m.isMidiClock())
    {
        if (config.clockSetsTempo)
            Tempo::get().clockTick (Time::getMillisecondCounterHiRes());
        return;
    }

    // only short messages matter here (CC, program change); SysEx and the like are ignored
    const int size = m.getRawDataSize();
    if (size <= 0 || size > 3 || m.isActiveSense() || m.isMidiStart() || m.isMidiStop() || m.isMidiContinue())
        return;

    const auto scope = hostFifo.write (1);
    if (scope.blockSize1 == 0)
        return;   // the message thread is far behind: drop it rather than block the audio

    auto& slot = hostMessages[(size_t) scope.startIndex1];
    std::memcpy (slot.bytes, m.getRawData(), (size_t) size);
    slot.size = size;
    triggerAsyncUpdate();
}

void FootController::handleAsyncUpdate()
{
    if (devicesChanged.exchange (false))
        inputDevicesChanged();

    std::vector<MidiMessage> pending;
    {
        const ScopedLock sl (lock);
        pending.swap (queue);
    }

    {
        const auto scope = hostFifo.read (hostFifo.getNumReady());
        auto take = [&] (int start, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                const auto& s = hostMessages[(size_t) (start + i)];
                pending.emplace_back (s.bytes, s.size);
            }
        };
        take (scope.startIndex1, scope.blockSize1);
        take (scope.startIndex2, scope.blockSize2);

        if (scope.blockSize1 + scope.blockSize2 > 0)
        {
            const ScopedLock sl (lock);
            lastMessage = "DAW:  " + pending.back().getDescription();
        }
    }

    for (auto& m : pending)
    {
        eventMs = m.getTimeStamp();   // 0 for MIDI from the DAW
        handleMessage (m);
        eventMs = 0.0;
    }

    sendChangeMessage();   // MIDI monitor
}

void FootController::handleMessage (const MidiMessage& m)
{
    if (config.channel > 0 && m.getChannel() != config.channel)
        return;

    if (m.isProgramChange())
    {
        if (config.programChangeLoadsPreset && onLoadPreset)
        {
            const int index = jlimit (0, PresetLibrary::numPresets - 1, m.getProgramChangeNumber());
            browseBank = PresetLibrary::bankOf (index);
            loadSavedPreset (index);
        }
        return;
    }

    if (! m.isController())
        return;

    const int cc = m.getControllerNumber();
    const int value = m.getControllerValue();

    if (learnSwitch (cc, value))
        return;

    checkOneBasedController (cc, value);

    for (int sw = 0; sw < numSwitches; ++sw)
        if (config.ccs[(size_t) sw] == cc)
        {
            if (config.toggleSwitches)
            {
                tapMs = eventMs;
                tap (sw);
                tapMs = 0.0;
            }
            else if (value >= 64)
                switchDown (sw, false);
            else
                switchUp (sw, false);
            return;
        }

    engine.handleExpressionCC (cc, value);
}

//==============================================================================
void FootController::setSwitchCC (int sw, int cc)
{
    if (! isPositiveAndBelow (sw, numSwitches))
        return;
    config.ccs[(size_t) sw] = cc;
    ccsFromSettings = true;   // chosen by hand: never shifted automatically
    saveConfig();
}

void FootController::startLearningSwitches()
{
    learnStep = 0;
    learned = config.ccs;
    learnPending = -1;
    learnPedals.reset();
    for (auto& h : held)
        h = {};
    sendChangeMessage();
}

void FootController::stopLearningSwitches()
{
    // stopped part way: nothing learned so far is used (a half-learned set could map two switches to one CC)
    learnStep = -1;
    learnPending = -1;
    sendChangeMessage();
}

bool FootController::learnSwitch (int cc, int value)
{
    if (learnStep < 0)
        return false;

    if (! isPositiveAndBelow (cc, 128))
        return true;

    // An expression pedal moving sends in-between values; a switch sends 127 / 0 (or one fixed "on" value).
    // A CC seen with an in-between value twice in a row is a pedal and is never learned.
    if (value > 0 && value < 127 && learnPending == cc)
        learnPedals.set ((size_t) cc);
    if (learnPedals[(size_t) cc])
    {
        learnPending = -1;
        return true;
    }

    int taught = -1;
    if (config.toggleSwitches)
    {
        // a toggle sends one message per press: only the end values count
        if (value == 0 || value == 127)
            taught = cc;
        else
            learnPending = cc;   // in-between: wait and see whether another one follows (a pedal)
    }
    else
    {
        // momentary: a press (>= 64) followed by its release (< 64) on the same CC teaches it
        if (value >= 64)
            learnPending = cc;
        else if (learnPending == cc)
            taught = cc;
        else
            learnPending = -1;
    }

    if (taught < 0)
        return true;

    learnPending = -1;
    for (int i = 0; i < learnStep; ++i)
        if (learned[(size_t) i] == taught)
            return true;   // already taken by an earlier switch

    learned[(size_t) learnStep] = taught;
    Logger::writeToLog ("Footswitch " + String (learnStep + 1) + " learned: CC " + String (taught));

    if (++learnStep >= numSwitches)
    {
        learnStep = -1;
        config.ccs = learned;
        ccsFromSettings = true;
        saveConfig();   // also tells the MIDI panel
        if (onMessage)
            onMessage ("Footswitches learned: CC " + String (config.ccs[0]) + ", " + String (config.ccs[1]) + ", " + String (config.ccs[2])
                       + ", " + String (config.ccs[3]) + ", " + String (config.ccs[4]) + ", " + String (config.ccs[5]));
    }
    else
    {
        sendChangeMessage();
    }
    return true;
}

void FootController::checkOneBasedController (int cc, int value)
{
    // The default mapping is the Live Logic's factory CC 0-5. A controller that numbers its switches CC 1-6 makes
    // every switch act one to the right (switch 1 -> 2 ...) and its switch 6 sends CC 6, which no switch has. A clean
    // press and release of CC 6 (127, then 0, nothing in between - not an expression pedal) gives it away: shift
    // the mapping to CC 1-6. Only while the mapping is the default CC 0-5 (also when it is marked as set: a session
    // from another computer could carry that mark without the numbers, and with CC 0-5 no switch uses CC 6 anyway).
    if (config.toggleSwitches || config.ccs != Config().ccs || cc != 6)
        return;

    if (value == 127)
    {
        oneBasedProbe = 1;
        return;
    }

    if (value == 0 && oneBasedProbe == 1)
    {
        for (int i = 0; i < numSwitches; ++i)
            config.ccs[(size_t) i] = i + 1;
        ccsFromSettings = true;
        saveConfig();
        Logger::writeToLog ("Footswitches: the controller sends CC 1-6 - switch mapping shifted to CC 1-6");
        if (onMessage)
            onMessage ("Footswitches: your controller sends CC 1-6 - NeuralChain now maps them to switches 1-6. "
                       "Press switch 6 again.");
        return;
    }

    oneBasedProbe = 0;   // anything else on CC 6: a pedal or a knob, not a switch
}

//==============================================================================
void FootController::switchDown (int sw, bool fromScreen)
{
    if (! isPositiveAndBelow (sw, numSwitches))
        return;

    auto& h = held[(size_t) sw];
    h.down = true;
    h.holdFired = false;
    h.fromScreen = fromScreen;
    h.since = Time::getMillisecondCounter();
    h.downMs = eventMs > 0.0 ? eventMs : Time::getMillisecondCounterHiRes();

    // nothing to hold for: it fires on press, not on release (a looper switch is in time with your foot)
    if (! hasHoldAction (sw, fromScreen))
    {
        h.holdFired = true;   // the release does nothing
        tapMs = h.downMs;
        tap (sw);
        tapMs = 0.0;
    }
}

void FootController::switchUp (int sw, bool)
{
    if (! isPositiveAndBelow (sw, numSwitches))
        return;

    auto& h = held[(size_t) sw];
    const bool wasDown = h.down;
    h.down = false;

    if (wasDown && ! h.holdFired)
    {
        tapMs = h.downMs;   // the looper goes back to when the switch went down
        tap (sw);
        tapMs = 0.0;
    }
}

bool FootController::hasHoldAction (int sw, bool fromScreen) const
{
    // the same rules as holdAction, in the same order
    if (isTunerOpen && isTunerOpen())                    return true;
    if (sw == 2 && onToggleMetronome)                    return true;
    if (sw == 3 || sw == 4 || sw == 5)                   return true;
    if (mode == Mode::looper && (sw == 0 || sw == 1))    return true;
    if (fromScreen && onSwitchMenu)                      return true;
    return false;
}

void FootController::timerCallback()
{
    const auto now = Time::getMillisecondCounter();

    for (int sw = 0; sw < numSwitches; ++sw)
    {
        auto& h = held[(size_t) sw];
        if (h.down && ! h.holdFired && now - h.since >= (uint32) config.holdMs)
            h.holdFired = holdAction (sw, h.fromScreen);
    }
}

bool FootController::holdAction (int sw, bool fromScreen)
{
    if (isTunerOpen && isTunerOpen())
    {
        if (onToggleTuner) onToggleTuner();
        return true;
    }

    // every mode, controller and screen: hold 3 = click, 4 = tuner, 5 = previous mode, 6 = next mode
    if (sw == 2 && onToggleMetronome)
    {
        onToggleMetronome();
        sendChangeMessage();
        return true;
    }

    if (sw == 3)
    {
        if (onToggleTuner) onToggleTuner();
        return true;
    }

    if (sw == 4)
    {
        previousMode();
        return true;
    }

    if (sw == 5)
    {
        nextMode();
        return true;
    }

    // LOOPER: hold 1 = record the output, hold 2 = clear
    if (mode == Mode::looper && sw == 0)
    {
        if (onToggleRecording) onToggleRecording();
        sendChangeMessage();
        return true;
    }

    if (mode == Mode::looper && sw == 1)
    {
        Looper::get().clear();
        sendChangeMessage();
        return true;
    }

    if (fromScreen && onSwitchMenu)
    {
        onSwitchMenu (sw);
        return true;
    }

    return false;   // no hold action: the release counts as a tap
}

void FootController::tap (int sw)
{
    if (isTunerOpen && isTunerOpen())
    {
        if (onToggleTuner) onToggleTuner();
        return;
    }

    switch (mode)
    {
        case Mode::scenes:
            if (sw < ChainEngine::numScenes)
                engine.selectScene (sw);
            else
                nextMode();
            break;

        case Mode::stomps:
            if (sw < ChainEngine::numStomps)
            {
                if (auto* p = engine.getStomp (sw))
                    engine.setEngaged (p, ! p->isEngaged());
            }
            else
            {
                nextMode();
            }
            break;

        case Mode::presets:
            if (sw < PresetLibrary::perBank)
            {
                loadSavedPreset (browseBank * PresetLibrary::perBank + sw);
            }
            else
            {
                setBrowseBank (browseBank + (sw == 4 ? -1 : 1));
            }
            break;

        case Mode::looper:
        {
            auto& looper = Looper::get();
            switch (sw)
            {
                case 0:  looper.pressMain (tapMs); break;
                case 1:  looper.pressStop (tapMs); break;
                case 2:  if (onSaveLoop) onSaveLoop(); break;
                case 3:  looper.toggleMute(); break;
                case 4:  if (looper.canUndo()) looper.undo(); break;
                case 5:  if (looper.canRedo()) looper.redo(); break;
                default: nextMode(); break;
            }
            break;
        }

        case Mode::setlist:
        {
            const int song = getShownSong();
            if (song < 0)
                break;
            if (sw < Setlists::maxPresetsPerSong)
            {
                loadSongPreset (song, sw);
            }
            else
            {
                // PREV / NEXT SONG: its first preset (when no song was played yet, NEXT starts the first song)
                if (const int target = getSongBeside (sw == 4 ? -1 : 1); target >= 0)
                    loadSongPreset (target, 0);
            }
            break;
        }
    }

    sendChangeMessage();
}

int FootController::getShownSong() const
{
    if (setlists == nullptr || setlists->getNumSongs() == 0)
        return -1;
    return jmax (0, setlists->getPosition());
}

int FootController::getSongBeside (int direction) const
{
    if (setlists == nullptr)
        return -1;

    const int position = setlists->getPosition();
    const int step = position >= 0 ? direction : 1;
    for (int i = position >= 0 ? position + direction : 0; isPositiveAndBelow (i, setlists->getNumSongs()); i += step)
        if (setlists->getPreset (i, 0) >= 0)
            return i;
    return -1;
}

void FootController::loadSavedPreset (int index)
{
    if (getPresetName && getPresetName (index).isEmpty())
    {
        if (onMessage)
            onMessage ("Preset " + PresetLibrary::shortLocation (index) + " is empty - the sound stays as it is");
        return;
    }

    if (onLoadPreset)
        onLoadPreset (index);
}

void FootController::loadSongPreset (int song, int index)
{
    if (setlists == nullptr)
        return;

    const int slot = setlists->getPreset (song, index);
    if (slot < 0)
        return;

    setlists->setPosition (song);   // before the load: the app preloads this song's other presets afterwards
    loadSavedPreset (slot);
}

void FootController::setBrowseBank (int bank)
{
    browseBank = (bank + PresetLibrary::numBanks) % PresetLibrary::numBanks;
    sendChangeMessage();
}

void FootController::setMode (Mode m)
{
    mode = m;
    if (mode == Mode::presets && getCurrentPreset)
        browseBank = PresetLibrary::bankOf (getCurrentPreset());
    AppSettings::get().setValue ("footMode", (int) mode);
    sendChangeMessage();

    if (mode == Mode::setlist && onSetlistMode)
        onSetlistMode();
}

void FootController::nextMode()
{
    setMode ((Mode) (((int) mode + 1) % numModes));
}

void FootController::previousMode()
{
    setMode ((Mode) (((int) mode + numModes - 1) % numModes));
}

String FootController::modeName (Mode m)
{
    switch (m)
    {
        case Mode::scenes:  return "SCENES";
        case Mode::stomps:  return "STOMPS";
        case Mode::presets: return "PRESETS";
        case Mode::looper:  return "LOOPER";
        case Mode::setlist: return "SETLIST";
    }
    return {};
}

Colour FootController::sceneColour (int scene)
{
    static const uint32 colours[] = { 0xff5fd0e6, 0xffe9c46a, 0xffff4d42, 0xffa77be8, 0xff45c27a, 0xfff4a261 };
    return Colour (colours[(size_t) jlimit (0, 5, scene)]);
}

FootController::SwitchInfo FootController::describe (int sw) const
{
    SwitchInfo info;
    const auto next = modeName ((Mode) (((int) mode + 1) % numModes));
    const auto prev = modeName ((Mode) (((int) mode + numModes - 1) % numModes));

    switch (mode)
    {
        case Mode::scenes:
            if (sw < ChainEngine::numScenes)
            {
                info.label = engine.getSceneName (sw);
                info.sub = "SCENE " + String::charToString ((juce_wchar) ('A' + sw));
                if (info.label == info.sub)
                    info.sub = {};
                info.colour = sceneColour (sw);
                info.lit = engine.getCurrentScene() == sw;
            }
            break;

        case Mode::stomps:
            if (sw < ChainEngine::numStomps)
            {
                if (auto* p = engine.getStomp (sw))
                {
                    info.label = p->getSpec().title();
                    info.sub = p->getSpec().sourceName();
                    info.colour = ModuleTypes::effectColour (ModuleTypes::isPedal (p->getSpec().role) ? p->getSpec().effectType
                                                                                                     : ModuleTypes::roleName (p->getSpec().role));
                    info.lit = p->isEngaged();
                }
                else
                {
                    info.label = "-";
                    info.sub = sw < 2 ? "hold to assign" : "assign from a block";
                    info.colour = Colour (0xff3a3f4b);
                    info.enabled = false;
                }
            }
            break;

        case Mode::presets:
            if (sw < PresetLibrary::perBank)
            {
                const int index = browseBank * PresetLibrary::perBank + sw;
                info.label = getPresetName ? getPresetName (index) : String();
                if (info.label.isEmpty())
                {
                    info.label = "empty";
                    info.enabled = false;
                }
                info.sub = PresetLibrary::shortLocation (index);
                info.colour = Colour (0xff2ec4b6);
                info.lit = getCurrentPreset && getCurrentPreset() == index;
            }
            else
            {
                info.label = sw == 4 ? "BANK -" : "BANK +";
                info.sub = "BANK " + String (browseBank + 1).paddedLeft ('0', 2);
                info.colour = Colour (0xffe6e8ec);
            }
            break;

        case Mode::looper:
        {
            const auto& looper = Looper::get();
            const auto state = looper.getState();
            auto mmss = [] (double s) { const int t = (int) s; return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2); };
            const Colour red (0xffff4d42), green (0xff45c27a), white (0xffe6e8ec);

            switch (sw)
            {
                case 0:
                    switch (state)
                    {
                        case Looper::State::empty:       info.label = "REC";  info.sub = "start a loop";  info.colour = red; break;
                        case Looper::State::recording:   info.label = "PLAY"; info.sub = "rec " + mmss (looper.getRecordedSeconds()); info.colour = red; info.lit = true; break;
                        case Looper::State::playing:     info.label = "DUB";  info.sub = mmss (looper.getPositionSeconds()) + " / " + mmss (looper.getLengthSeconds()); info.colour = green; info.lit = true; break;
                        case Looper::State::overdubbing: info.label = "PLAY"; info.sub = "overdub " + mmss (looper.getPositionSeconds()); info.colour = red; info.lit = true; break;
                        case Looper::State::stopped:     info.label = "PLAY"; info.sub = "stopped " + mmss (looper.getLengthSeconds()); info.colour = green; break;
                    }
                    if (const int w = looper.getWaiting(); w != 0)
                    {
                        // sync to click: counting in to the bar line
                        const int beats = looper.getBeatsToStart();
                        info.label = w == 1 ? "COUNT-IN" : "WAIT";
                        info.sub = beats > 0 ? String (beats) + (w == 1 ? " to rec" : " to play") : String ("next bar");
                        info.colour = w == 1 ? red : green;
                        info.lit = true;
                    }
                    break;

                case 1:
                    info.label = looper.getWaiting() != 0 ? "CANCEL" : (state == Looper::State::stopped ? "PLAY" : "STOP");
                    info.sub = "from the top";
                    info.colour = white;
                    info.enabled = state != Looper::State::empty || looper.getWaiting() != 0;
                    break;

                case 2:
                    info.label = "SAVE LOOP";
                    info.sub = "to a WAV file";
                    info.colour = Colour (0xff5fd0e6);
                    info.enabled = looper.hasLoop();
                    break;

                case 3:
                    info.label = looper.isMuted() ? "UNMUTE" : "MUTE";
                    info.sub = looper.isMuted() ? "loop muted" : "the loop, in time";
                    info.colour = Colour (0xffa77be8);
                    info.lit = looper.isMuted();
                    info.enabled = looper.hasLoop();
                    break;

                case 4:
                    info.label = "UNDO";
                    info.sub = "last overdub";
                    info.colour = Colour (0xffe9c46a);
                    info.enabled = looper.canUndo();
                    break;

                case 5:
                    info.label = "REDO";
                    info.sub = "last undo";
                    info.colour = Colour (0xffe9c46a);
                    info.enabled = looper.canRedo();
                    break;

                default:
                    break;
            }
            break;
        }

        case Mode::setlist:
        {
            const Colour songColour (0xfff4a261);
            const int numSongs = setlists != nullptr ? setlists->getNumSongs() : 0;
            const int song = getShownSong();
            const bool started = setlists != nullptr && setlists->getPosition() >= 0;

            // a song without a name is called after its first preset
            auto songTitle = [this] (int pos) -> String
            {
                const auto* s = setlists != nullptr ? setlists->getSong (pos) : nullptr;
                if (s == nullptr)
                    return {};
                if (s->name.isNotEmpty())
                    return s->name;
                return ! s->presets.empty() && getPresetName ? getPresetName (s->presets.front()) : String ("Song " + String (pos + 1));
            };

            if (sw < Setlists::maxPresetsPerSong)
            {
                const int slot = song >= 0 ? setlists->getPreset (song, sw) : -1;
                if (slot >= 0)
                {
                    info.label = getPresetName ? getPresetName (slot) : String();
                    if (info.label.isEmpty())
                        info.label = "empty slot";
                    info.sub = String (song + 1) + ". " + songTitle (song);
                    info.colour = songColour;
                    info.lit = started && getCurrentPreset && getCurrentPreset() == slot;
                }
                else
                {
                    info.label = "-";
                    info.sub = numSongs == 0 && sw == 0 ? "empty setlist" : String();
                    info.colour = Colour (0xff3a3f4b);
                    info.enabled = false;
                }
            }
            else
            {
                const bool prev = sw == 4;
                info.label = prev ? "PREV SONG" : "NEXT SONG";
                const int target = getSongBeside (prev ? -1 : 1);
                info.sub = target >= 0 ? String (target + 1) + ". " + songTitle (target)
                                                                 : (prev ? String ("first song") : String ("last song"));
                info.colour = Colour (0xffe6e8ec);
                info.enabled = target >= 0;
            }
            break;
        }
    }

    if (mode == Mode::looper && sw == 0)
    {
        // hold 1 = record the output to a file (not the loop - the tap records that); while it runs: the time
        const auto& rec = Recorder::get();
        info.hold = rec.isRecording() ? "HOLD: END FILE " + String ((int) rec.getSeconds() / 60) + ":"
                                            + String ((int) rec.getSeconds() % 60).paddedLeft ('0', 2)
                                      : String ("HOLD: TO FILE");
    }
    if (mode == Mode::looper && sw == 1) info.hold = "HOLD: CLEAR";
    if (sw == 2 && onToggleMetronome)    info.hold = "HOLD: CLICK";
    if (sw == 3) info.hold = "HOLD: TUNER";
    if (sw == 4) info.hold = "HOLD: " + prev;   // every mode: hold switch 5 = previous mode
    if (sw == 5) info.hold = "HOLD: " + next;   // every mode: hold switch 6 = next mode

    return info;
}
