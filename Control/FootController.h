#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"

/** The six footswitches - on screen and on a MIDI foot controller such as the Blackstar Live Logic.

    Live Logic setup (rear MODE switch):
      CUSTOM mode - switches 1-6 send CC 0-5 (factory default). Set them to MOMENTARY in the Live Logic editor so
                    NeuralChain sees press and release and can tell a tap from a hold. (TOGGLE also works: every
                    message counts as a tap, holds are not available.)
      PATCH mode  - switches 1-4 send program changes in banks of four, 5 / 6 = bank down / up. NeuralChain loads
                    preset N for program change N (bank N/4, preset N%4) - the same layout as its preset library.
      EXP 1 / 2   - send CCs; map them to any knob with MIDI learn (long-press a knob).
      Clock       - the Live Logic's MIDI clock (internal clock + its tap switch) sets the plugins' tempo.

    Footswitch layout (tap / hold):
               1        2        3        4        5                  6
      SCENES   A        B        C        D        E   hold: TUNER    MODE (next)
      STOMPS   stomp 1  stomp 2  stomp 3  stomp 4  stomp 5 hold: TUNER MODE (next)
      PRESETS  A        B        C        D        BANK - hold: TUNER BANK +  hold: MODE
      LOOPER   REC/PLAY/DUB  STOP (hold: CLEAR)  UNDO (hold: REDO)  SAVE LOOP  RECORD (hold: TUNER)  MODE
    On the controller, holding switch 4 starts / stops the metronome in every mode.
    While the tuner is open any switch closes it. */
class FootController final : public ChangeBroadcaster,
                             private MidiInputCallback,
                             private AsyncUpdater,
                             private Timer
{
public:
    static constexpr int numSwitches = 6;
    enum class Mode { scenes = 0, stomps, presets, looper };
    static constexpr int numModes = 4;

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
    std::function<void()> onToggleMetronome;      // hold switch 4 on the controller
    std::function<void()> onSaveLoop, onToggleRecording;   // LOOPER mode
    std::function<bool()> isTunerOpen;
    std::function<void (int sw)> onSwitchMenu;    // long-press of an on-screen switch without a hold action

    /** Plugin version: MIDI from the DAW track (any thread, like a MIDI input). */
    void handleHostMidi (const MidiMessage& m)    { handleIncomingMidiMessage (nullptr, m); }

    // MIDI setup
    Config& getConfig() noexcept                  { return config; }
    void saveConfig();
    StringArray getInputNames() const;
    bool isInputEnabled (const String& name) const;
    void setInputEnabled (const String& name, bool);
    void refreshInputs();                         // enables a connected Live Logic automatically
    String getLastMessageText() const;
    bool hasLiveLogic() const;

private:
    void handleIncomingMidiMessage (MidiInput*, const MidiMessage&) override;
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void handleMessage (const MidiMessage&);
    void tap (int sw);
    bool holdAction (int sw, bool fromScreen);
    void loadConfig();

    AudioDeviceManager& deviceManager;
    ChainEngine& engine;
    Config config;
    Mode mode = Mode::scenes;
    int browseBank = 0;

    struct Held { bool down = false; bool holdFired = false; bool fromScreen = false; uint32 since = 0; };
    std::array<Held, numSwitches> held;

    CriticalSection lock;
    std::vector<MidiMessage> queue;
    String lastMessage;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FootController)
};
