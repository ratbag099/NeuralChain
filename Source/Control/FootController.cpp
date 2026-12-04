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
    startTimer (40);
}

FootController::~FootController()
{
    stopTimer();
    deviceManager.removeMidiInputDeviceCallback ({}, this);
    cancelPendingUpdate();
}

//==============================================================================
void FootController::loadConfig()
{
    auto& s = AppSettings::get();
    config.channel = (int) s.getValue ("midiChannel", 0);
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
        queue.push_back (m);
        lastMessage = (source != nullptr ? source->getName() + ":  " : String()) + m.getDescription();
    }
    triggerAsyncUpdate();
}

void FootController::handleAsyncUpdate()
{
    std::vector<MidiMessage> pending;
    {
        const ScopedLock sl (lock);
        pending.swap (queue);
    }

    for (auto& m : pending)
        handleMessage (m);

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
            onLoadPreset (index);
        }
        return;
    }

    if (! m.isController())
        return;

    const int cc = m.getControllerNumber();
    const int value = m.getControllerValue();

    for (int sw = 0; sw < numSwitches; ++sw)
        if (config.ccs[(size_t) sw] == cc)
        {
            if (config.toggleSwitches)
                tap (sw);
            else if (value >= 64)
                switchDown (sw, false);
            else
                switchUp (sw, false);
            return;
        }

    engine.handleExpressionCC (cc, value);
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
}

void FootController::switchUp (int sw, bool)
{
    if (! isPositiveAndBelow (sw, numSwitches))
        return;

    auto& h = held[(size_t) sw];
    const bool wasDown = h.down;
    h.down = false;

    if (wasDown && ! h.holdFired)
        tap (sw);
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

    if (sw == 4)
    {
        if (onToggleTuner) onToggleTuner();
        return true;
    }

    if (sw == 5)
    {
        nextMode();
        return true;
    }

    if (mode == Mode::looper && sw == 1)
    {
        Looper::get().clear();
        sendChangeMessage();
        return true;
    }

    if (mode == Mode::looper && sw == 2)
    {
        Looper::get().redo();
        sendChangeMessage();
        return true;
    }

    // hold switch 4 on the controller: metronome on / off (on screen the long press keeps its menu)
    if (sw == 3 && ! fromScreen && onToggleMetronome)
    {
        onToggleMetronome();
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
                if (onLoadPreset)
                    onLoadPreset (browseBank * PresetLibrary::perBank + sw);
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
                case 0:  looper.pressMain(); break;
                case 1:  looper.pressStop(); break;
                case 2:  if (looper.canUndo()) looper.undo(); else if (looper.canRedo()) looper.redo(); break;
                case 3:  if (onSaveLoop) onSaveLoop(); break;
                case 4:  if (onToggleRecording) onToggleRecording(); break;
                default: nextMode(); break;
            }
            break;
        }
    }

    sendChangeMessage();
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
}

void FootController::nextMode()
{
    setMode ((Mode) (((int) mode + 1) % numModes));
}

String FootController::modeName (Mode m)
{
    switch (m)
    {
        case Mode::scenes:  return "SCENES";
        case Mode::stomps:  return "STOMPS";
        case Mode::presets: return "PRESETS";
        case Mode::looper:  return "LOOPER";
    }
    return {};
}

Colour FootController::sceneColour (int scene)
{
    static const uint32 colours[] = { 0xff5fd0e6, 0xffe9c46a, 0xffff4d42, 0xffa77be8, 0xff45c27a };
    return Colour (colours[(size_t) jlimit (0, 4, scene)]);
}

FootController::SwitchInfo FootController::describe (int sw) const
{
    SwitchInfo info;
    const auto next = modeName ((Mode) (((int) mode + 1) % numModes));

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
                    info.sub = "hold to assign";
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
                    info.hold = "HOLD: CLEAR";
                    break;

                case 2:
                    info.label = looper.canUndo() || ! looper.canRedo() ? "UNDO" : "REDO";
                    info.sub = "last overdub";
                    info.colour = Colour (0xffe9c46a);
                    info.enabled = looper.canUndo() || looper.canRedo();
                    info.hold = "HOLD: REDO";
                    break;

                case 3:
                    info.label = "SAVE LOOP";
                    info.sub = "to a WAV file";
                    info.colour = Colour (0xff5fd0e6);
                    info.enabled = looper.hasLoop();
                    break;

                case 4:
                {
                    const bool rec = Recorder::get().isRecording();
                    info.label = rec ? "STOP REC" : "RECORD";
                    info.sub = rec ? mmss (Recorder::get().getSeconds()) : "the output";
                    info.colour = red;
                    info.lit = rec;
                    break;
                }

                default:
                    break;
            }
            break;
        }
    }

    if (sw == 5 && mode != Mode::presets)
    {
        info.label = "MODE";
        info.sub = "next: " + next;
        info.colour = Colour (0xffe6e8ec);
    }

    if (sw == 3 && hasLiveLogic()) info.hold = "HOLD: CLICK";
    if (sw == 4) info.hold = "HOLD: TUNER";
    if (sw == 5 && mode == Mode::looper) info.hold = "TAP / HOLD";
    if (sw == 5) info.hold = mode == Mode::presets ? "HOLD: MODE" : "TAP / HOLD";

    return info;
}
