#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include <bitset>
#include "Presets/Setlists.h"

/** The six footswitches - on screen and on a MIDI foot controller such as the Blackstar Live Logic.

    Live Logic setup (rear MODE switch):
      CUSTOM mode - switches 1-6 send CC 0-5 (factory default; some units / editor setups send CC 1-6 - NeuralChain
                    notices that from the first press of switch 6 and shifts its mapping, and MIDI > LEARN SWITCHES
                    teaches it any other numbers). Set them to MOMENTARY in the Live Logic editor so
                    NeuralChain sees press and release and can tell a tap from a hold. (TOGGLE also works: every
                    message counts as a tap, holds are not available.)
      PATCH mode  - switches 1-4 send program changes in banks of four, 5 / 6 = bank down / up. NeuralChain loads
                    preset N for program change N (bank N/4, preset N%4) - the same layout as its preset library.
      EXP 1 / 2   - send CCs; map them to any knob with MIDI learn (long-press a knob).
      Clock       - the Live Logic's MIDI clock (internal clock + its tap switch) sets the plugins' tempo.

    Footswitch layout (taps):
               1        2        3        4        5          6
      SCENES   A        B        C        D        E          F
      STOMPS   stomp 1  stomp 2  stomp 3  stomp 4  stomp 5    stomp 6
      PRESETS  A        B        C        D        BANK -     BANK +
      LOOPER   REC/PLAY/DUB  STOP  SAVE LOOP  MUTE  UNDO  REDO
      SETLIST  preset 1 preset 2 preset 3 preset 4 PREV SONG  NEXT SONG
               (the presets of the current song of the active setlist; prev / next load that song's first preset)
    Holds, every mode, controller and screen: 3 = CLICK (metronome on / off), 4 = TUNER, 5 = previous mode,
    6 = next mode. LOOPER: hold 1 = RECORD the output, hold 2 = CLEAR. On screen, holding 1 or 2 otherwise opens that switch's menu.
    While the tuner is open any switch closes it. */
class FootController final : public ChangeBroadcaster,
                             private MidiInputCallback,
                             private AsyncUpdater,
                             private Timer
{
public:
    static constexpr int numSwitches = 6;
    enum class Mode { scenes = 0, stomps, presets, looper, setlist };   // saved as numbers: add new modes at the end
    static constexpr int numModes = 5;

    struct Config
    {
        int channel = 0;                                  // 0 = any
        std::array<int, numSwitches> ccs { 0, 1, 2, 3, 4, 5 };
        bool toggleSwitches = false;                      // controller sends TOGGLE instead of MOMENTARY
        int holdMs = 600;
        bool programChangeLoadsPreset = true;
        bool clockSetsTempo = true;
    };

    struct SwitchInfo
    {
        String label;      // big text
        String sub;        // small text under it
        String hold;       // "HOLD: TUNER"
        Colour colour;
        bool lit = false;
        bool enabled = true;
    };

    FootController (AudioDeviceManager&, ChainEngine&);
    ~FootController() override;

    Mode getMode() const noexcept                 { return mode; }
    void setMode (Mode);
    void nextMode();
    void previousMode();
    static String modeName (Mode);

    SwitchInfo describe (int sw) const;
    static Colour sceneColour (int scene);

    /** Switch pressed / released - from MIDI, the screen or the keyboard. */
    void switchDown (int sw, bool fromScreen);
    void switchUp (int sw, bool fromScreen);

    int getBrowseBank() const noexcept            { return browseBank; }
    void setBrowseBank (int bank);

    // Hooks into the app
    std::function<void (int presetIndex)> onLoadPreset;
    std::function<int()> getCurrentPreset;
    std::function<String (int presetIndex)> getPresetName;
    std::function<void()> onToggleTuner;
    std::function<void()> onToggleMetronome;      // hold switch 3
    std::function<void()> onSaveLoop, onToggleRecording;   // LOOPER mode
    std::function<bool()> isTunerOpen;
    std::function<void (int sw)> onSwitchMenu;    // long-press of an on-screen switch without a hold action

    /** SETLIST mode: the setlists to step through (owned by the app; nullptr = none). */
    Setlists* setlists = nullptr;
    /** SETLIST mode: the song on switches 1-4 (the one playing, or the first). -1 = empty setlist. */
    int getShownSong() const;
    /** PREV (-1) / NEXT (+1) SONG: the nearest song with a preset (songs without one are passed over), -1 = none. */
    int getSongBeside (int direction) const;
    /** Called when SETLIST mode is entered (the app preloads the song's presets). */
    std::function<void()> onSetlistMode;

    /** Plugin version: MIDI from the DAW track. Called from the audio thread only: no locks, no allocation. */
    void handleHostMidi (const MidiMessage& m);

    // MIDI setup
    Config& getConfig() noexcept                  { return config; }
    void saveConfig();
    StringArray getInputNames() const;
    bool isInputEnabled (const String& name) const;
    void setInputEnabled (const String& name, bool);
    void refreshInputs();                         // enables a connected Live Logic automatically
    String getLastMessageText() const;
    bool hasLiveLogic() const;
    /** MIDI inputs in use that were unplugged and are not back yet. */
    const StringArray& getLostInputs() const noexcept   { return lostInputs; }

    /** Sets switch 'sw' (0-5) to a CC by hand. */
    void setSwitchCC (int sw, int cc);

    /** LEARN SWITCHES: press the controller's switches 1 to 6 in turn; each one's CC becomes that switch's. */
    void startLearningSwitches();
    void stopLearningSwitches();
    /** The switch (0-5) waiting for its press, -1 when not learning. */
    int getLearningSwitch() const noexcept        { return learnStep; }

    /** Shown to the user (e.g. "Footswitches: the controller sends CC 1-6 - mapping shifted"). */
    std::function<void (const String&)> onMessage;

private:
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage&) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void handleMessage (const MidiMessage&);
    void tap (int sw);
    bool holdAction (int sw, bool fromScreen);
    /** Whether holdAction would do something (same rules, no action). A switch without one fires on press. */
    bool hasHoldAction (int sw, bool fromScreen) const;
    double eventMs = 0.0;      // when the MIDI message being handled arrived (0 = not from MIDI input)
    double tapMs = 0.0;        // when the switch of the tap being handled went down (looper timing)
    void loadConfig();
    bool learnSwitch (int cc, int value);
    void checkOneBasedController (int cc, int value);

    AudioDeviceManager& deviceManager;
    ChainEngine& engine;

    // a controller plugged in (again) while the app runs
    void inputDevicesChanged();
    StringArray lostInputs;
    Array<MidiDeviceInfo> knownInputs;             // the devices at the last change
    std::atomic<bool> devicesChanged { false };    // set on any thread, handled on the message thread
    MidiDeviceListConnection deviceListConnection;

    Config config;
    Mode mode = Mode::scenes;
    int browseBank = 0;
    /** Loads a saved preset; an empty slot only says so (it would replace the sound with a default chain). */
    void loadSavedPreset (int index);
    void loadSongPreset (int song, int index);  // SETLIST mode: plays preset 'index' of song 'song'
    int learnStep = -1;
    std::array<int, numSwitches> learned {};   // CCs taught so far - used only once all six are in
    int learnPending = -1;                     // momentary: the CC pressed, waiting for its release
    std::bitset<128> learnPedals;              // CCs that sent in-between values while learning: pedals, not switches
    bool ccsFromSettings = false;   // the user (or a learn) set the switch CCs - never shifted automatically
    int oneBasedProbe = 0;          // 1: CC 6 went to 127 (a switch press?), waiting for its 0

    struct Held { bool down = false; bool holdFired = false; bool fromScreen = false; uint32 since = 0; double downMs = 0.0; };
    std::array<Held, numSwitches> held;

    CriticalSection lock;
    std::vector<MidiMessage> queue;
    String lastMessage;

    // MIDI from the DAW (plugin version): the audio thread is the only writer, the message thread the only reader
    struct ShortMessage { uint8 bytes[3] {}; int size = 0; };
    static constexpr int hostFifoSize = 256;
    AbstractFifo hostFifo { hostFifoSize };
    std::array<ShortMessage, hostFifoSize> hostMessages;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FootController)
};
