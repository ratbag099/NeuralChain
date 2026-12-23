#include "Audio/Recorder.h"
#include "Settings/AppSettings.h"

Recorder::~Recorder()
{
    shutdown();
}

void Recorder::shutdown()
{
    stop();
    thread.stopThread (2000);
}

File Recorder::getFolder()
{
    const auto saved = AppSettings::get().getValue ("recordFolder", String()).toString();
    if (saved.isNotEmpty() && File (saved).isDirectory())
        return File (saved);
    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("NeuralChain Recordings");
}

void Recorder::setFolder (const File& f)
{
    AppSettings::get().setValue ("recordFolder", f.getFullPathName());
}

String Recorder::start()
{
    if (recording.load())
        return {};

    const double rate = sr.load();
    if (rate <= 0.0)
        return "The audio device is not running.";

    auto folder = getFolder();
    folder.createDirectory();
    file = folder.getNonexistentChildFile ("Recording " + Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S"), ".wav", false);

    std::unique_ptr<FileOutputStream> out (file.createOutputStream());
    if (out == nullptr)
        return "Could not create " + file.getFullPathName();

    WavAudioFormat wav;
    std::unique_ptr<AudioFormatWriter> w (wav.createWriterFor (out.get(), rate, 2, 24, {}, 0));
    if (w == nullptr)
        return "Could not write " + file.getFullPathName();
    out.release();   // the writer owns the stream now

    if (! thread.isThreadRunning())
        thread.startThread();

    auto threaded = std::make_unique<AudioFormatWriter::ThreadedWriter> (w.release(), thread, (int) (rate * 2.0));
    written = 0;
    fileRate = rate;
    rateChanged = false;
    {
        const SpinLock::ScopedLockType sl (writerLock);
        writer = std::move (threaded);
    }
    recording = true;
    if (sr.load() != rate)
        rateChanged = true;   // changed while the file was being created
    return {};
}

void Recorder::stop()
{
    if (! recording.exchange (false))
        return;

    std::unique_ptr<AudioFormatWriter::ThreadedWriter> old;
    {
        const SpinLock::ScopedLockType sl (writerLock);
        old = std::move (writer);
    }
    old.reset();   // flushes the rest and closes the file
}

bool Recorder::finishIfRateChanged()
{
    if (! recording.load() || ! rateChanged.load())
        return false;

    stop();
    return true;
}

void Recorder::process (const AudioBuffer<float>& buffer)
{
    if (! recording.load() || rateChanged.load())
        return;

    const SpinLock::ScopedTryLockType tl (writerLock);
    if (! tl.isLocked() || writer == nullptr)
        return;

    const float* chans[2] = { buffer.getReadPointer (0), buffer.getReadPointer (buffer.getNumChannels() > 1 ? 1 : 0) };
    if (writer->write (chans, buffer.getNumSamples()))
        written += buffer.getNumSamples();
}
