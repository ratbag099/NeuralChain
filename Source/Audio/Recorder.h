#pragma once
#include "Common.h"

/** Records the output (after the master level and the looper, without the metronome click) to a 24-bit WAV file.
    The audio thread only hands samples to a background writer thread. Files go to Documents/NeuralChain Recordings
    (changeable), named by date and time. */
class Recorder
{
public:
    static Recorder& get()
    {
        static Recorder r;
        return r;
    }

    ~Recorder();
    /** Before JUCE shuts down: finishes the file and stops the writer thread. */
    void shutdown();

    /** Message thread. Returns an error text or {}. */
    String start();
    void stop();
    bool isRecording() const noexcept            { return recording.load(); }
    File getFile() const                         { return file; }
    double getSeconds() const noexcept           { return sr > 0.0 ? (double) written.load() / sr : 0.0; }

    static File getFolder();
    static void setFolder (const File&);

    void prepare (double sampleRate)             { sr = sampleRate; }
    /** Audio thread. */
    void process (const AudioBuffer<float>&);

private:
    Recorder() = default;

    TimeSliceThread thread { "NeuralChain recorder" };
    std::unique_ptr<AudioFormatWriter::ThreadedWriter> writer;
    SpinLock writerLock;
    std::atomic<bool> recording { false };
    std::atomic<int64> written { 0 };
    std::atomic<double> sr { 0.0 };
    File file;
};
