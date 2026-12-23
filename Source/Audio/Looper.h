#pragma once
#include "Common.h"

/** Global looper on the master output (not a block: it takes no slot and keeps playing while presets change).

    Records what you hear after the whole chain and the master level, plays the loop back mixed into the output.
    Main switch: RECORD -> PLAY (closes the loop) -> OVERDUB -> PLAY ... ; STOP stops / plays again from the top.
    Undo / redo for the last three overdubs. Loops can be saved as WAV files and loaded back.

    Lock to tempo: closing the loop rounds its length to whole bars of the tempo and beats per bar (the metronome's),
    recording on until the bar ends (or cutting a few ms when you pressed just after it).

    Sync to click: REC waits for the next bar line of the metronome and starts recording on beat 1 - if the click was
    off, REC starts it and counts in one bar first. PLAY after STOP also waits for the next bar. The loop closes on a
    bar line (like lock to tempo), so it stays in time with the click and with tempo-synced delays. Pressing again
    while it waits cancels.

    Memory: the loop and four overdub layers of getMaxSeconds() each, allocated when the audio starts, so undo never has to
    copy and nothing is allocated while playing. Folding an old overdub into the loop (or clearing an undone one)
    happens a little per audio block. */
class Looper
{
public:
    static Looper& get()
    {
        static Looper l;
        return l;
    }

    enum class State { empty = 0, recording, playing, overdubbing, stopped };
    static constexpr int undoLevels = 3;

    /** Longest loop in seconds: 90, 180 or 300 (saved globally by the UI). Memory grows with it - the loop and its
        four layers take about 40 bytes per sample (5 x stereo float): 90 s at 48 kHz is ~170 MB, 300 s ~575 MB.
        Changing it reallocates at once (message thread); a loop that is there is kept (cut if it is now too long). */
    static constexpr double defaultMaxSeconds = 90.0;
    double getMaxSeconds() const noexcept    { return maxSecs.load(); }
    void setMaxSeconds (double seconds);

    // Commands (message thread). They take effect at the sample where they were pressed, one audio block later
    // (no jitter); atMs = when the switch went down (Time::getMillisecondCounterHiRes, 0 = now). Closing the first
    // recording with a press that arrives late (a switch that fires on release) closes it where it was pressed.
    void pressMain (double atMs = 0.0);
    void pressStop (double atMs = 0.0)       { post (cmdStop, atMs); }
    void clear()                             { post (cmdClear); }
    void undo()                              { post (cmdUndo); }
    void redo()                              { post (cmdRedo); }
    /** Mute: the loop keeps running in time but is not heard (fades over 5 ms). CLEAR unmutes. */
    void toggleMute()                        { muted = ! muted.load(); }
    bool isMuted() const noexcept            { return muted.load(); }

    State getState() const noexcept          { return (State) state.load(); }
    bool canUndo() const noexcept            { return undoable.load() > 0; }
    bool canRedo() const noexcept            { return redoable.load() > 0; }
    int getUndoCount() const noexcept        { return undoable.load(); }
    bool hasLoop() const noexcept            { return loopLength.load() > 0; }
    double getLengthSeconds() const noexcept;
    double getPositionSeconds() const noexcept;
    double getRecordedSeconds() const noexcept;   // while recording the first pass

    float getLevelDb() const noexcept        { return levelDb.load(); }
    void setLevelDb (float db)               { levelDb = jlimit (-60.0f, 6.0f, db); }

    /** Lock to tempo: the loop becomes whole bars of the tempo (beats per bar from the metronome). Saved globally. */
    bool isLockedToTempo() const noexcept    { return lockToTempo.load(); }
    void setLockedToTempo (bool);
    /** Bars of the loop when locked (0 when free or empty). */
    int getBars() const noexcept             { return bars.load(); }

    /** Loop join: how long the end of the loop crossfades into its start, 4 .. 50 ms (saved globally). */
    int getJoinMs() const noexcept           { return joinMs.load(); }
    void setJoinMs (int ms)                  { joinMs = jlimit (4, 50, ms); }
    /** End trim: added to where a free (not tempo-locked) loop ends, -50 .. +50 ms - for a switch you tend to hit a
        little late (negative) or early (positive). Saved globally. */
    int getEndTrimMs() const noexcept        { return endTrimMs.load(); }
    void setEndTrimMs (int ms)               { endTrimMs = jlimit (-50, 50, ms); }

    /** Sync to click (see above). Saved globally. Implies whole-bar loops. */
    bool isSyncedToClick() const noexcept    { return syncToClick.load(); }
    void setSyncedToClick (bool on)          { syncToClick = on; }

    /** Waiting for the bar line: 0 no, 1 to start recording, 2 to start playing. */
    int getWaiting() const noexcept          { return waiting.load(); }
    /** Beats until the waiting action starts (count-in display), 0 if unknown. */
    int getBeatsToStart() const noexcept     { return beatsToStart.load(); }

    /** Writes the loop (all active layers) as a 24-bit WAV. A whole-bar loop (lock to tempo / sync to click) also
        gets its tempo, bars and beats per bar in the file (an ACID chunk, which DAWs read too). Message thread.
        Returns an error text or {}. */
    String save (const File&);
    /** Loads a WAV (resampled to the current rate) as the loop, stopped. Message thread. Returns an error or {}. */
    String load (const File&);

    /** What a saved loop file holds (read from its header only). bpm / bars are 0 when the file does not say. */
    struct LoopInfo
    {
        File file;
        double seconds = 0.0, bpm = 0.0;
        int bars = 0, beatsPerBar = 0;
        Time saved;
    };
    static LoopInfo describe (const File&);
    /** Every saved loop in the folder, newest first. */
    static std::vector<LoopInfo> listLoops();

    /** Jam to a saved loop: loads it, takes its tempo and beats per bar (when 'setTempo' and the file has them, so the
        click and tempo-synced delays fit), and starts it - on the next bar when synced to the click. */
    String jam (const File&, bool setTempo);

    /** Default: Documents/NeuralChain Loops (changeable). */
    static File getFolder();
    static void setFolder (const File&);
    /** A new file name in the folder with the date and time. */
    static File newLoopFile();
    /** Saved loops, newest first. */
    static Array<File> savedLoops (int maxCount);

    /** prepareToPlay of the master stage: allocates the buffers (once per sample rate). */
    void prepare (double sampleRate, int maxBlockSize);

    /** Audio thread: records 'buffer' (the master output) and adds the loop to it. 'audible' false = record nothing,
        play nothing (output muted, e.g. tuner open) - the loop keeps its position. 'ppqStart' is the tempo grid
        position at the start of the block (needed by sync to click; without it a synced start happens at once). */
    void process (AudioBuffer<float>& buffer, bool audible, double ppqStart = -1.0);

    int getLoopLengthSamples() const noexcept    { return loopLength.load(); }

private:
    Looper();

    enum Command { cmdMain = 1, cmdStop, cmdClear, cmdUndo, cmdRedo };
    static constexpr int numLayers = undoLevels + 1;
    enum class LayerUse { free, kept, cleaning };

    void post (int, double atMs = 0.0);
    void handle (int command, int lateSamples = 0);   // late: samples it should have happened before now
    void startOverdub();
    void endOverdub();
    /** Ends the first recording: the loop is length samples; recorded (>= length) were recorded - the overhang past
        the end is crossfaded into the start at once. */
    void closeLoop (int length, int recorded);
    /** A free loop closes here: now (minus lateSamples) plus the end trim. False if it records on to closeAt. */
    bool closeFree (int lateSamples);
    void resetLayers();
    void publishUndo();
    /** (Re)allocates the buffers for this rate and length (bufferLock held). The loop as you hear it is kept:
        flattened into the base, resampled to the new rate and cut to the new length; the undo history is lost. */
    void allocate (double newRate, double seconds);
    /** Background work: fold the oldest overdub into the loop / clear an undone one, a little per block. */
    void doCleaning (int maxSamples);
    int lockedLength (int recorded) const;
    bool locked() const noexcept             { return lockToTempo.load() || syncToClick.load(); }
    enum class Arm { none = 0, record = 1, play = 2 };
    void arm (Arm what);

    AbstractFifo fifo { 64 };
    std::array<int, 64> commands {};
    std::array<double, 64> commandTimes {};   // ms, when pressed
    SpinLock postLock;

    SpinLock bufferLock;   // held by load on the message thread; the audio thread skips a block meanwhile
    CriticalSection allocLock;           // the buffers are not reallocated while save copies them (never the audio thread)
    std::atomic<bool> saving { false };  // folding / clearing layers waits, so save sees every overdub exactly once

    AudioBuffer<float> base;
    std::array<AudioBuffer<float>, numLayers> layers;
    int capacity = 0;
    double sr = 0.0;
    std::atomic<double> maxSecs { defaultMaxSeconds };

    std::atomic<int> state { (int) State::empty };
    std::atomic<int> loopLength { 0 }, playPos { 0 }, recPos { 0 }, bars { 0 };
    std::atomic<int> undoable { 0 }, redoable { 0 };
    std::atomic<float> levelDb { 0.0f };
    std::atomic<bool> lockToTempo { false }, syncToClick { false }, countInRequested { false };
    std::atomic<int> waiting { 0 }, beatsToStart { 0 };
    std::atomic<int> joinMs { 10 }, endTrimMs { 0 };
    std::atomic<bool> muted { false };
    float muteGain = 1.0f;       // audio thread: follows muted

    // audio thread
    std::array<LayerUse, numLayers> use {};
    std::array<bool, numLayers> layerOn {};
    std::vector<int> stack;      // kept overdubs, oldest first; stack[0 .. top) are on, the rest undone (redo-able)
    int top = 0;
    int writeLayer = -1;
    struct Job { int layer = -1; bool merge = false; int pos = 0; };
    std::vector<Job> jobs;       // cleaning queue (reserved, no allocation while playing)
    int closeAt = -1;            // locked loop: recording ends here
    bool stopWhenClosed = false; // locked loop: STOP was pressed while recording - stop once it closes at the bar
    int blendRemaining = 0, blendLength = 0, blendFrom = 0;   // live blend of the join: pos blendFrom .. blendLength
    double lastBlockMs = 0.0;    // when the previous block started (command timing)
    float playGain = 0.0f;
    bool stopping = false;

    // sync to click (audio thread)
    Arm armed = Arm::none;
    double blockPpq = -1.0;      // tempo grid position at the start of the current block (-1 unknown)
    double armPpq = 0.0;         // where it was armed
    double armTarget = -1.0;     // the bar line it starts on (-1: not known yet - the click has not placed beat 1)
    bool armCountIn = false;     // the click was started by REC: one bar of count-in first
};
