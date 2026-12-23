#pragma once
#include "Common.h"

/** Built-in metronome: a click generated here (no plugin involved), mixed into the output after the master level.

    The click follows the app's tempo (Tempo): it lands on the same beat grid the hosted plugins see, so it stays in time
    with tempo-synced delays. Starting it puts bar 1 on the next beat. The settings are global (saved in the app
    settings); a preset can carry its own copy (ChainEngine: "Metronome" element). */
class Metronome
{
public:
    static Metronome& get()
    {
        static Metronome m;
        return m;
    }

    struct Settings
    {
        double bpm = 120.0;
        int beats = 4;          // beats per bar, 2 - 7
        bool accent = true;     // louder, higher click on beat 1
        float volume = 0.6f;    // 0 - 1
        int sound = 0;          // 0 soft, 1 wood, 2 bright
    };

    static constexpr int numSounds = 3;

    // Controls (message thread)
    bool isRunning() const noexcept             { return running.load(); }
    void setRunning (bool on)                   { running = on; }
    void toggle()                               { running = ! running.load(); }

    int getBeats() const noexcept               { return beats.load(); }
    /** The bar starts again only if the number changes: every preset change sets it, and beat 1 must stay put. */
    void setBeats (int b)                       { b = jlimit (2, 7, b); if (beats.exchange (b) != b) restartBar = true; }
    bool getAccent() const noexcept             { return accent.load(); }
    void setAccent (bool a)                     { accent = a; }
    float getVolume() const noexcept            { return volume.load(); }
    void setVolume (float v)                    { volume = jlimit (0.0f, 1.0f, v); }
    int getSound() const noexcept               { return sound.load(); }
    void setSound (int s)                       { sound = jlimit (0, numSounds - 1, s); }

    /** The current values (bpm from Tempo). */
    Settings getSettings() const;
    /** Applies values; the tempo is left alone while a MIDI clock is setting it. */
    void applySettings (const Settings&);

    /** The global copy in the app settings. */
    void loadFromSettings();
    void saveToSettings() const;
    /** Set by the engine: the loaded preset has its own metronome settings, so changes are not the global ones. */
    void setFromPreset (bool b) noexcept        { fromPreset = b; }
    bool isFromPreset() const noexcept          { return fromPreset.load(); }

    /** Where the click plays: 0 = the main output (mixed after the master level), 1 = outputs 3/4, 2 = 5/6, 3 = 7/8.
        Global (it depends on the audio interface), not stored in presets. */
    int getOutputPair() const noexcept          { return outputPair.load(); }
    void setOutputPair (int p)                  { outputPair = jlimit (0, 3, p); }
    /** Set by the engine: true while the click node is connected to the chosen output pair. If the interface has no
        such outputs, the click falls back to the main output. */
    void setRoutedSeparately (bool b)           { routedSeparately = b; }
    bool isRoutedSeparately() const noexcept    { return routedSeparately.load(); }

    /** Audio thread (prepareToPlay): room for the click of one block when it goes to its own outputs. */
    void prepare (int maxBlockSize)             { clickBuffer.setSize (2, jmax (1, maxBlockSize), false, true, false); clickSamples = 0; }
    /** Audio thread: the click of the current block, for the click node (own outputs). */
    void copyClickTo (AudioBuffer<float>&);

    /** For the button: which beat of the bar the last click was, and when (Time::getMillisecondCounter). */
    int getLastBeatInBar() const noexcept       { return lastBeatInBar.load(); }
    uint32 getLastBeatMs() const noexcept       { return lastBeatMs.load(); }

    /** The tempo-grid beat (Tempo ppq) that is beat 1 of the click's bars, or -1 while the click is stopped or has not
        placed its first beat yet. Bar lines are at anchor + k * beats. (Read by the looper on the audio thread.) */
    int64 getBarAnchor() const noexcept         { return anchorBeat.load(); }

    /** Audio thread. Adds the click for the beats that start inside this block. 'ppqStart' / 'ppqEnd' are the
        tempo grid position at the start and end of the block (from Tempo, read before and after advance()). */
    void process (AudioBuffer<float>& buffer, double ppqStart, double ppqEnd, double sampleRate, bool audible);

private:
    Metronome() = default;

    struct Voice
    {
        bool active = false;
        int age = 0;               // samples since the click started
        double phase1 = 0.0, phase2 = 0.0, inc1 = 0.0, inc2 = 0.0;
        float amp = 0.0f, tau = 0.01f, partial2 = 0.0f;
        int length = 0;
    };

    void startVoice (Voice&, int beatInBar, double sampleRate) const;

    std::atomic<bool> running { false }, fromPreset { false };
    std::atomic<int> beats { 4 }, sound { 0 };
    std::atomic<bool> accent { true }, restartBar { false };
    std::atomic<float> volume { 0.6f };
    std::atomic<int> outputPair { 0 };
    std::atomic<bool> routedSeparately { false };
    AudioBuffer<float> clickBuffer;
    int clickSamples = 0;
    std::atomic<int> lastBeatInBar { 0 };
    std::atomic<uint32> lastBeatMs { 0 };
    std::atomic<int64> anchorBeat { -1 };

    // audio thread only
    bool wasRunning = false, anchorPending = false;
    int64 startBeat = 0;
    Voice voice;
};
