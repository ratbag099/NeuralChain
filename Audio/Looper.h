#pragma once
#include "Common.h"

/** Global looper on the master output (not a block: it takes no slot and keeps playing while presets change).

    Records what you hear after the whole chain and the master level, plays the loop back mixed into the output.
    Main switch: RECORD -> PLAY (closes the loop) -> OVERDUB -> PLAY ... ; STOP stops / plays again from the top.
    One level of undo / redo for the last overdub. Loops can be saved as WAV files and loaded back.

    The loop length is free; it is kept in samples so it can later be locked to the tempo (whole bars).

    Memory: three stereo buffers of maxSeconds (base loop + two overdub layers, so undo never has to copy). */
class Looper
{
public:
    static Looper& get()
    {
        static Looper l;
        return l;
    }

    enum class State { empty = 0, recording, playing, overdubbing, stopped };
    static constexpr double maxSeconds = 90.0;

    // Commands (message thread; they run at the start of the next audio block)
    void pressMain()                         { post (cmdMain); }
    void pressStop()                         { post (cmdStop); }
    void clear()                             { post (cmdClear); }
    void undo()                              { post (cmdUndo); }
    void redo()                              { post (cmdRedo); }

    State getState() const noexcept          { return (State) state.load(); }
    bool canUndo() const noexcept            { return undoable.load(); }
    bool canRedo() const noexcept            { return redoable.load(); }
    bool hasLoop() const noexcept            { return loopLength.load() > 0; }
    double getLengthSeconds() const noexcept;
    double getPositionSeconds() const noexcept;
    double getRecordedSeconds() const noexcept;   // while recording the first pass

    float getLevelDb() const noexcept        { return levelDb.load(); }
    void setLevelDb (float db)               { levelDb = jlimit (-60.0f, 6.0f, db); }

    /** Writes the loop (all active layers) as a 24-bit WAV. Message thread. Returns an error text or {}. */
    String save (const File&);
    /** Loads a WAV (resampled to the current rate) as the loop, stopped. Message thread. Returns an error or {}. */
    String load (const File&);

    /** Default: Documents/NeuralChain Loops (changeable). */
    static File getFolder();
    static void setFolder (const File&);
    /** A new file name in the folder with the date and time. */
    static File newLoopFile();

    /** prepareToPlay of the master stage: allocates the buffers (once per sample rate). */
    void prepare (double sampleRate, int maxBlockSize);

    /** Audio thread: records 'buffer' (the master output) and adds the loop to it. 'audible' false = record nothing,
        play nothing (output muted, e.g. tuner open) - the loop keeps its position. */
    void process (AudioBuffer<float>& buffer, bool audible);

    /** Rendering helpers for tests. */
    int getLoopLengthSamples() const noexcept    { return loopLength.load(); }

private:
    Looper() = default;

    enum Command { cmdMain = 1, cmdStop, cmdClear, cmdUndo, cmdRedo };
    void post (int);
    void handle (int command);
    void startOverdub();
    void finishMerge (int maxSamples);
    void closeLoop();

    // command queue (message -> audio)
    AbstractFifo fifo { 64 };
    std::array<int, 64> commands {};
    SpinLock postLock;

    SpinLock bufferLock;   // held by load / save on the message thread; the audio thread skips a block meanwhile

    AudioBuffer<float> base;            // the loop
    std::array<AudioBuffer<float>, 2> layers;   // overdubs: the last one (undoable) and the one being merged
    int capacity = 0;
    double sr = 0.0;

    std::atomic<int> state { (int) State::empty };
    std::atomic<int> loopLength { 0 }, playPos { 0 }, recPos { 0 };
    std::atomic<bool> undoable { false }, redoable { false };
    std::atomic<float> levelDb { 0.0f };

    // audio thread
    int writeLayer = -1;                  // layer the current overdub writes to
    int lastLayer = -1;                   // the most recent overdub (undo target)
    std::array<bool, 2> layerOn { false, false };
    int mergeLayer = -1, mergePos = 0;    // a layer being folded into the base (or zeroed if it was undone)
    bool mergeDiscard = false;
    int blendRemaining = 0, blendLength = 0;
    float playGain = 0.0f;
    bool stopping = false;
};
