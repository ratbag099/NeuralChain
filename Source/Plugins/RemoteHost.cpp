#include "Plugins/RemoteHost.h"

namespace
{
    constexpr uint32 pipeMagic = 0x4e43524d;   // "NCRM"
    const String workerFlag = "--nc-remote-host";

    enum Msg : int
    {
        // NeuralChain -> helper
        load = 1, prepare, release, process, setParam, getText, getState, setState, showEditor, hideEditor,
        // helper -> NeuralChain
        loaded = 101, ack, processed, paramChanged, text, state
    };

    MemoryBlock message (int type, std::function<void (MemoryOutputStream&)> body = {})
    {
        MemoryBlock block;
        MemoryOutputStream out (block, false);
        out.writeInt (type);
        if (body)
            body (out);
        out.flush();
        return block;
    }

    void writeBlock (MemoryOutputStream& out, const MemoryBlock& b)
    {
        out.writeInt64 ((int64) b.getSize());
        out.write (b.getData(), b.getSize());
    }

    MemoryBlock readBlock (MemoryInputStream& in)
    {
        MemoryBlock b;
        const auto size = in.readInt64();
        if (size > 0 && size < (int64) 512 * 1024 * 1024)
            in.readIntoMemoryBlock (b, (ssize_t) size);
        return b;
    }

    void writeAudio (MemoryOutputStream& out, const AudioBuffer<float>& buffer, int numSamples)
    {
        out.writeInt (buffer.getNumChannels());
        out.writeInt (numSamples);
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            out.write (buffer.getReadPointer (c), sizeof (float) * (size_t) numSamples);
    }

    void readAudio (MemoryInputStream& in, AudioBuffer<float>& buffer)
    {
        const int numCh = in.readInt(), n = in.readInt();
        for (int c = 0; c < numCh; ++c)
        {
            if (c < buffer.getNumChannels() && n <= buffer.getNumSamples())
                in.read (buffer.getWritePointer (c), (int) sizeof (float) * n);
            else
                in.skipNextBytes ((int64) sizeof (float) * n);
        }
    }

    void onMessageThread (std::function<void()> fn)
    {
        if (MessageManager::getInstance()->isThisTheMessageThread())
        {
            fn();
            return;
        }
        WaitableEvent done;
        MessageManager::callAsync ([&] { fn(); done.signal(); });
        done.wait();
    }
}

std::function<void (const String&)> RemoteHost::onCrashed;

//==============================================================================
// NeuralChain side: the plugin instance that lives in a helper process

class RemotePluginInstance;

class RemoteParam final : public AudioPluginInstance::HostedParameter
{
public:
    RemoteParam (RemotePluginInstance& o, int i) : owner (o), index (i) {}

    String id, name, label, currentText;
    float value = 0.0f, defaultValue = 0.0f;
    int steps = 0x7fffffff;
    bool discrete = false, boolean = false;

    float getValue() const override                      { return value; }
    void setValue (float v) override;
    float getDefaultValue() const override               { return defaultValue; }
    String getName (int maximumLength) const override    { return name.substring (0, maximumLength); }
    String getLabel() const override                     { return label; }
    int getNumSteps() const override                     { return steps; }
    bool isDiscrete() const override                     { return discrete; }
    bool isBoolean() const override                      { return boolean; }
    String getText (float v, int maximumLength) const override;
    float getValueForText (const String& t) const override { return t.getFloatValue(); }
    String getParameterID() const override               { return id; }

    /** The plugin changed it (helper side). */
    void remoteChanged (float v, const String& t)
    {
        {
            const SpinLock::ScopedLockType sl (textLock);
            currentText = t;
        }
        if (std::abs (v - value) < 1.0e-7f)
            return;
        value = v;
        sendValueChangedMessageToListeners (v);
    }

    mutable SpinLock textLock;

private:
    RemotePluginInstance& owner;
    const int index;
};

class RemotePluginInstance final : public AudioPluginInstance,
                                   private InterprocessConnection
{
public:
    /** The helper process died (crashed): this instance is silent for good. */
    bool isDead() const noexcept                            { return dead.load(); }

    explicit RemotePluginInstance (const PluginDescription& d)
        : AudioPluginInstance (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                                .withOutput ("Out", AudioChannelSet::stereo(), true)),
          InterprocessConnection (false, pipeMagic),
          desc (d)
    {
    }

    ~RemotePluginInstance() override
    {
        closing = true;
        watchdog.signalThreadShouldExit();
        watchdog.stopThread (1000);
        if (isConnected())
            send (message (Msg::hideEditor));
        disconnect();
        if (child.isRunning() && ! child.waitForProcessToFinish (2000))
            child.kill();
    }

    String launch (double sampleRate, int samplesPerBlock)
    {
        const auto pipeName = "nc-" + Uuid().toDashedString();
        if (! createPipe (pipeName, -1, true))
            return "Could not open a pipe for the helper process";

        const StringArray args { File::getSpecialLocation (File::currentExecutableFile).getFullPathName(), workerFlag, pipeName };
        if (! child.start (args, 0))
            return "Could not start the helper process";

        if (! connected.wait (15000))
            return "The helper process did not answer";

        watchdog.startThread();

        const int id = nextId++;
        auto reply = request (id, message (Msg::load, [&] (MemoryOutputStream& out)
        {
            out.writeInt (id);
            out.writeString (desc.createXml()->toString());
            out.writeDouble (sampleRate);
            out.writeInt (samplesPerBlock);
        }), 90000);

        if (! reply)
            return dead ? "The plugin crashed while loading (in its helper process)" : "The plugin took too long to load";

        MemoryInputStream in (*reply, false);
        in.readInt();   // type
        in.readInt();   // id
        if (! in.readBool())
            return in.readString();

        in.readString();
        setLatencySamples (in.readInt());
        tailSeconds = in.readDouble();
        const int numParams = in.readInt();

        for (int i = 0; i < numParams; ++i)
        {
            auto p = std::make_unique<RemoteParam> (*this, i);
            p->id = in.readString();
            p->name = in.readString();
            p->label = in.readString();
            p->defaultValue = in.readFloat();
            p->steps = in.readInt();
            p->discrete = in.readBool();
            p->boolean = in.readBool();
            p->value = in.readFloat();
            p->currentText = in.readString();
            params.push_back (p.get());
            addHostedParameter (std::move (p));
        }

        setRateAndBufferSizeDetails (sampleRate, samplesPerBlock);
        audioOut.setSize (2, jmax (samplesPerBlock, 64));
        return {};
    }

    // ---- parameters
    void sendParam (int index, float v)
    {
        send (message (Msg::setParam, [&] (MemoryOutputStream& out) { out.writeInt (index); out.writeFloat (v); }));
    }

    String textFor (int index, float v)
    {
        auto* p = params[(size_t) index];
        {
            const SpinLock::ScopedLockType sl (p->textLock);
            if (std::abs (v - p->value) < 1.0e-6f && p->currentText.isNotEmpty())
                return p->currentText;
        }

        const int id = nextId++;
        auto reply = request (id, message (Msg::getText, [&] (MemoryOutputStream& out) { out.writeInt (id); out.writeInt (index); out.writeFloat (v); }), 400);
        if (! reply)
            return String (v, 2);

        MemoryInputStream in (*reply, false);
        in.readInt();
        in.readInt();
        return in.readString();
    }

    // ---- AudioProcessor
    const String getName() const override                   { return desc.name; }
    void fillInPluginDescription (PluginDescription& d) const override { d = desc; }

    void prepareToPlay (double sampleRate, int samplesPerBlock) override
    {
        audioOut.setSize (2, jmax (samplesPerBlock, 64));
        outgoing.ensureSize ((size_t) (64 + 2 * jmax (samplesPerBlock, 64) * (int) sizeof (float)));
        const int id = nextId++;
        request (id, message (Msg::prepare, [&] (MemoryOutputStream& out) { out.writeInt (id); out.writeDouble (sampleRate); out.writeInt (samplesPerBlock); }), 20000);
    }

    void releaseResources() override                        { send (message (Msg::release)); }

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        const int n = buffer.getNumSamples();
        if (dead.load() || n > audioOut.getNumSamples())
        {
            buffer.clear();
            return;
        }

        const int seq = ++audioSeq;
        {
            MemoryOutputStream out (outgoing, false);
            out.writeInt (Msg::process);
            out.writeInt (seq);
            writeAudio (out, buffer, n);
            out.flush();
            outgoing.setSize (out.getDataSize());
        }

        audioDone.reset();
        send (outgoing);

        // a few block lengths at most: the helper is late or gone -> silence rather than stalling the audio
        const int waitMs = jmax (50, (int) (4000.0 * n / jmax (1.0, getSampleRate())));
        if (! audioDone.wait (waitMs) || dead.load())
        {
            buffer.clear();
            ++missedBlocks;
            return;
        }

        const SpinLock::ScopedLockType sl (audioLock);
        for (int c = 0; c < jmin (2, buffer.getNumChannels()); ++c)
            buffer.copyFrom (c, 0, audioOut, c, 0, n);
    }

    double getTailLengthSeconds() const override            { return tailSeconds; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override              { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock& dest) override
    {
        const int id = nextId++;
        if (auto reply = request (id, message (Msg::getState, [&] (MemoryOutputStream& out) { out.writeInt (id); }), 8000))
        {
            MemoryInputStream in (*reply, false);
            in.readInt();
            in.readInt();
            lastState = readBlock (in);
        }
        dest = lastState;   // the last known state if the helper is gone
    }

    void setStateInformation (const void* data, int size) override
    {
        lastState = MemoryBlock (data, (size_t) size);
        const int id = nextId++;
        request (id, message (Msg::setState, [&] (MemoryOutputStream& out) { out.writeInt (id); writeBlock (out, lastState); }), 8000);
    }

    bool hasEditor() const override                         { return true; }

    AudioProcessorEditor* createEditor() override
    {
        // the plugin's window belongs to the helper process: it opens there, this is just a note
        struct Note final : public AudioProcessorEditor
        {
            explicit Note (RemotePluginInstance& p) : AudioProcessorEditor (p), owner (p)
            {
                setSize (460, 110);
                owner.send (message (Msg::showEditor));
            }
            ~Note() override        { owner.send (message (Msg::hideEditor)); }
            void paint (Graphics& g) override
            {
                g.fillAll (Colour (0xff14161c));
                g.setColour (Colour (0xffd3d6dc));
                g.setFont (FontOptions (16.0f));
                g.drawFittedText (owner.getName() + " runs in its own process: its window opened separately.",
                                  getLocalBounds().reduced (16), Justification::centred, 3);
            }
            RemotePluginInstance& owner;
        };
        return new Note (*this);
    }

private:
    friend class RemoteParam;

    struct Pending
    {
        WaitableEvent done;
        MemoryBlock reply;
        bool ok = false;
    };

    bool send (const MemoryBlock& m)
    {
        const ScopedLock sl (sendLock);
        return isConnected() && sendMessage (m);
    }

    std::optional<MemoryBlock> request (int id, const MemoryBlock& m, int timeoutMs)
    {
        if (dead.load())
            return std::nullopt;

        auto pending = std::make_shared<Pending>();
        {
            const ScopedLock sl (pendingLock);
            waiting[id] = pending;
        }

        const bool sent = send (m);
        const bool answered = sent && pending->done.wait (timeoutMs);

        const ScopedLock sl (pendingLock);
        waiting.erase (id);
        if (! answered || ! pending->ok)
            return std::nullopt;
        return pending->reply;
    }

    void connectionMade() override                          { connected.signal(); }

    void connectionLost() override   { helperGone(); }

    void helperGone()
    {
        if (closing || dead.exchange (true))
            return;

        audioDone.signal();
        {
            const ScopedLock sl (pendingLock);
            for (auto& w : waiting)
                w.second->done.signal();
        }

        const auto name = desc.name;
        MessageManager::callAsync ([name] { if (RemoteHost::onCrashed) RemoteHost::onCrashed (name); });
    }

    void messageReceived (const MemoryBlock& m) override
    {
        MemoryInputStream in (m, false);
        const int type = in.readInt();

        if (type == Msg::processed)
        {
            if (in.readInt() != audioSeq.load())
                return;   // a late answer to a block that already went silent
            {
                const SpinLock::ScopedLockType sl (audioLock);
                readAudio (in, audioOut);
            }
            audioDone.signal();
            return;
        }

        if (type == Msg::paramChanged)
        {
            const int index = in.readInt();
            const float v = in.readFloat();
            const auto t = in.readString();
            if (isPositiveAndBelow (index, (int) params.size()))
                params[(size_t) index]->remoteChanged (v, t);
            return;
        }

        // answers to requests: loaded / ack / text / state, all start with the request id
        const int id = in.readInt();
        const ScopedLock sl (pendingLock);
        if (auto it = waiting.find (id); it != waiting.end())
        {
            it->second->reply = m;
            it->second->ok = true;
            it->second->done.signal();
        }
    }

    /** The pipe does not always notice a dead helper: look at the process itself. */
    struct Watchdog final : public Thread
    {
        explicit Watchdog (RemotePluginInstance& o) : Thread ("NeuralChain helper watchdog"), owner (o) {}
        void run() override
        {
            while (! threadShouldExit() && ! owner.dead.load())
            {
                if (! owner.child.isRunning())
                {
                    owner.helperGone();
                    return;
                }
                wait (200);
            }
        }
        RemotePluginInstance& owner;
    };

    const PluginDescription desc;
    ChildProcess child;
    Watchdog watchdog { *this };
    WaitableEvent connected;
    std::atomic<bool> dead { false }, closing { false };
    std::atomic<int> nextId { 1 }, audioSeq { 0 };
    CriticalSection sendLock, pendingLock;
    std::map<int, std::shared_ptr<Pending>> waiting;
    std::vector<RemoteParam*> params;
    MemoryBlock outgoing, lastState;
    AudioBuffer<float> audioOut;
    SpinLock audioLock;
    WaitableEvent audioDone;
    double tailSeconds = 0.0;
    int missedBlocks = 0;
};

void RemoteParam::setValue (float v)
{
    {
        const SpinLock::ScopedLockType sl (textLock);
        currentText = {};   // the helper knows the text for the new value
    }
    value = v;
    owner.sendParam (index, v);
}

String RemoteParam::getText (float v, int maximumLength) const
{
    return owner.textFor (index, v).substring (0, maximumLength);
}

//==============================================================================
RemoteFormat::RemoteFormat (std::unique_ptr<AudioPluginFormat> realFormat) : inner (std::move (realFormat)) {}

void RemoteFormat::createPluginInstance (const PluginDescription& desc, double sampleRate, int samplesPerBlock, PluginCreationCallback callback)
{
    // starting the helper and loading the plugin takes a while: off the message thread
    Thread::launch ([desc, sampleRate, samplesPerBlock, callback]
    {
        auto instance = std::make_unique<RemotePluginInstance> (desc);
        const auto error = instance->launch (sampleRate, samplesPerBlock);
        if (error.isNotEmpty())
            instance = nullptr;

        auto shared = std::make_shared<std::unique_ptr<RemotePluginInstance>> (std::move (instance));
        MessageManager::callAsync ([shared, callback, error]
        {
            callback (std::unique_ptr<AudioPluginInstance> (shared->release()), error);
        });
    });
}

//==============================================================================
// Helper side: one plugin, served over the pipe

namespace
{
    class Worker final : private InterprocessConnection,
                         private AudioProcessorListener
    {
    public:
        explicit Worker (std::function<void (AudioPluginFormatManager&)> addFormats) : InterprocessConnection (false, pipeMagic)
        {
            if (addFormats)
                addFormats (formats);
        }

        ~Worker() override
        {
            if (plugin != nullptr)
                plugin->removeListener (this);
            disconnect();
            onMessageThread ([this] { window = nullptr; plugin = nullptr; });
        }

        bool start (const String& pipeName)   { return connectToPipe (pipeName, 10000); }

    private:
        void connectionMade() override {}

        void connectionLost() override
        {
            MessageManager::callAsync ([] { JUCEApplicationBase::quit(); });
        }

        void reply (const MemoryBlock& m)
        {
            const ScopedLock sl (sendLock);
            sendMessage (m);
        }

        void messageReceived (const MemoryBlock& m) override
        {
            MemoryInputStream in (m, false);
            const int type = in.readInt();

            switch (type)
            {
                case Msg::process:
                {
                    const int seq = in.readInt();
                    const int numCh = in.readInt(), n = in.readInt();
                    in.setPosition (in.getPosition() - 8);
                    buffer.setSize (jmax (2, numCh), n, false, false, true);
                    readAudio (in, buffer);
                    if (plugin != nullptr)
                        plugin->processBlock (buffer, midi);
                    midi.clear();

                    MemoryBlock out;
                    {
                        MemoryOutputStream o (out, false);
                        o.writeInt (Msg::processed);
                        o.writeInt (seq);
                        writeAudio (o, buffer, n);
                    }
                    reply (out);
                    break;
                }

                case Msg::setParam:
                {
                    const int index = in.readInt();
                    const float v = in.readFloat();
                    if (plugin != nullptr && isPositiveAndBelow (index, plugin->getParameters().size()))
                    {
                        applyingRemote = index;
                        plugin->getParameters()[index]->setValueNotifyingHost (v);
                        applyingRemote = -1;
                    }
                    break;
                }

                case Msg::getText:
                {
                    const int id = in.readInt(), index = in.readInt();
                    const float v = in.readFloat();
                    String t;
                    if (plugin != nullptr && isPositiveAndBelow (index, plugin->getParameters().size()))
                        t = plugin->getParameters()[index]->getText (v, 64);
                    reply (message (Msg::text, [&] (MemoryOutputStream& o) { o.writeInt (id); o.writeString (t); }));
                    break;
                }

                case Msg::load:          handleLoad (in); break;

                case Msg::prepare:
                {
                    const int id = in.readInt();
                    const double sr = in.readDouble();
                    const int block = in.readInt();
                    onMessageThread ([&]
                    {
                        if (plugin != nullptr)
                        {
                            plugin->setRateAndBufferSizeDetails (sr, block);
                            plugin->prepareToPlay (sr, block);
                        }
                    });
                    reply (message (Msg::ack, [&] (MemoryOutputStream& o) { o.writeInt (id); }));
                    break;
                }

                case Msg::release:
                    onMessageThread ([this] { if (plugin != nullptr) plugin->releaseResources(); });
                    break;

                case Msg::getState:
                {
                    const int id = in.readInt();
                    MemoryBlock st;
                    onMessageThread ([&] { if (plugin != nullptr) plugin->getStateInformation (st); });
                    reply (message (Msg::state, [&] (MemoryOutputStream& o) { o.writeInt (id); writeBlock (o, st); }));
                    break;
                }

                case Msg::setState:
                {
                    const int id = in.readInt();
                    const auto st = readBlock (in);
                    onMessageThread ([&] { if (plugin != nullptr) plugin->setStateInformation (st.getData(), (int) st.getSize()); });
                    reply (message (Msg::ack, [&] (MemoryOutputStream& o) { o.writeInt (id); }));
                    break;
                }

                case Msg::showEditor:
                    MessageManager::callAsync ([this] { showWindow (true); });
                    break;

                case Msg::hideEditor:
                    MessageManager::callAsync ([this] { showWindow (false); });
                    break;

                default:
                    break;
            }
        }

        void handleLoad (MemoryInputStream& in)
        {
            const int id = in.readInt();
            const auto xml = parseXML (in.readString());
            const double sr = in.readDouble();
            const int block = in.readInt();

            PluginDescription desc;
            String error;
            if (xml == nullptr || ! desc.loadFromXml (*xml))
                error = "Bad plugin description";

            if (error.isEmpty())
                onMessageThread ([&]
                {
                    plugin = formats.createPluginInstance (desc, sr, block, error);
                    if (plugin != nullptr)
                    {
                        plugin->enableAllBuses();
                        plugin->setRateAndBufferSizeDetails (sr, block);
                        plugin->prepareToPlay (sr, block);
                        plugin->addListener (this);
                    }
                });

            reply (message (Msg::loaded, [&] (MemoryOutputStream& o)
            {
                o.writeInt (id);
                o.writeBool (plugin != nullptr);
                if (plugin == nullptr)
                {
                    o.writeString (error.isNotEmpty() ? error : String ("Could not load the plugin"));
                    return;
                }

                o.writeString (plugin->getName());
                o.writeInt (plugin->getLatencySamples());
                o.writeDouble (plugin->getTailLengthSeconds());
                const auto& ps = plugin->getParameters();
                o.writeInt (ps.size());
                for (int i = 0; i < ps.size(); ++i)
                {
                    auto* p = ps[i];
                    auto* hosted = dynamic_cast<AudioPluginInstance::HostedParameter*> (p);
                    o.writeString (hosted != nullptr ? hosted->getParameterID() : String (i));
                    o.writeString (p->getName (256));
                    o.writeString (p->getLabel());
                    o.writeFloat (p->getDefaultValue());
                    o.writeInt (p->getNumSteps());
                    o.writeBool (p->isDiscrete());
                    o.writeBool (p->isBoolean());
                    o.writeFloat (p->getValue());
                    o.writeString (p->getCurrentValueAsText());
                }
            }));
        }

        void showWindow (bool show)
        {
            if (! show || plugin == nullptr)
            {
                if (window != nullptr && plugin != nullptr)
                    if (auto* ed = dynamic_cast<AudioProcessorEditor*> (window->getContentComponent()))
                        plugin->editorBeingDeleted (ed);
                window = nullptr;
                return;
            }

            if (window != nullptr)
            {
                window->toFront (true);
                return;
            }

            struct Win final : public DocumentWindow
            {
                Win (const String& n) : DocumentWindow (n, Colours::black, DocumentWindow::closeButton) {}
                void closeButtonPressed() override { setVisible (false); }
            };

            window = std::make_unique<Win> (plugin->getName() + " (separate process)");
            window->setUsingNativeTitleBar (true);
            window->setContentNonOwned (plugin->createEditorIfNeeded(), true);
            window->setAlwaysOnTop (true);
            window->centreWithSize (window->getWidth(), window->getHeight());
            window->setVisible (true);
        }

        void audioProcessorParameterChanged (AudioProcessor*, int index, float v) override
        {
            if (index == applyingRemote || plugin == nullptr)
                return;
            const auto t = plugin->getParameters()[index]->getText (v, 64);
            reply (message (Msg::paramChanged, [&] (MemoryOutputStream& o) { o.writeInt (index); o.writeFloat (v); o.writeString (t); }));
        }

        void audioProcessorChanged (AudioProcessor*, const ChangeDetails&) override {}

        AudioPluginFormatManager formats;
        std::unique_ptr<AudioPluginInstance> plugin;
        std::unique_ptr<DocumentWindow> window;
        AudioBuffer<float> buffer;
        MidiBuffer midi;
        CriticalSection sendLock;
        std::atomic<int> applyingRemote { -1 };
    };

    std::unique_ptr<Worker>& worker()
    {
        static std::unique_ptr<Worker> w;
        return w;
    }
}

bool RemoteHost::isWorkerCommandLine (const String& commandLine)
{
    return commandLine.contains (workerFlag);
}

void RemoteHost::startWorker (const String& commandLine, std::function<void (AudioPluginFormatManager&)> formats)
{
    const auto pipeName = commandLine.fromFirstOccurrenceOf (workerFlag, false, false).trim().upToFirstOccurrenceOf (" ", false, false).unquoted();
    worker() = std::make_unique<Worker> (std::move (formats));
    if (! worker()->start (pipeName))
        MessageManager::callAsync ([] { JUCEApplicationBase::quit(); });
}

void RemoteHost::stopWorker()
{
    worker() = nullptr;
}

bool RemoteHost::isDeadInstance (const AudioPluginInstance* p)
{
    auto* r = dynamic_cast<const RemotePluginInstance*> (p);
    return r != nullptr && r->isDead();
}
