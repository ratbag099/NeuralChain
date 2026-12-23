#pragma once
#include "Common.h"
#include "Modules/ModuleControls.h"
#include "Modules/ModuleTypes.h"
#include "Modules/ParamBinding.h"

/** One module of the chain: a hosted plugin instance in which only this module's section/pedal is active.
    Adds input/output gain, CPU and output metering.

    If the plugin could not be loaded the slot stays as a pass-through placeholder that keeps the saved state,
    so nothing is lost when the chain is saved again. All non-audio methods are for the message thread. */
class SlotProcessor final : public AudioProcessor,
                            private AudioProcessorListener,
                            private AsyncUpdater
{
public:
    SlotProcessor (const ModuleSpec& spec,
                   std::unique_ptr<AudioPluginInstance> pluginInstance,
                   const String& errorText,
                   MemoryBlock savedState);
    ~SlotProcessor() override;

    /** Called (message thread) after the plugin changed its latency while running, e.g. a NAM capture with another
        sample rate was loaded. The graph has to rebuild so latency compensation uses the new value. */
    std::function<void()> onLatencyChanged;

    /** A block that shares the plugin instance of a neighbouring block (see "Shared instances" below). */
    static std::unique_ptr<SlotProcessor> makeGuest (const ModuleSpec&, MemoryBlock state);

    const ModuleSpec& getSpec() const noexcept              { return spec; }
    /** The plugin this block runs in: its own, or the host's for a guest. */
    AudioPluginInstance* getInner() const noexcept          { return guest ? (host != nullptr ? host->inner.get() : nullptr) : inner.get(); }
    bool hasOwnInstance() const noexcept                    { return inner != nullptr; }
    /** Its plugin ran in a helper process that crashed: the instance is silent and must not be reused. */
    bool isInstanceDead() const;
    const PluginDescription& getDescription() const noexcept { return spec.plugin; }
    bool isPlaceholder() const noexcept                     { return inner == nullptr && ! guest; }
    /** Built-in blocks (NAM capture, IR cab) can rename themselves after the file they play. */
    void setLabel (const String& l)                         { spec.label = l; }
    const String& getErrorText() const noexcept             { return error; }

    //==============================================================================
    // Module state (from the plugin's internal model)
    XmlElement* getModel() const noexcept                   { return model.get(); }
    void refreshModel();                                    // re-read after the plugin's own window changed things

    bool isModuleOn() const noexcept                        { return moduleOn; }
    void setModuleOn (bool);                                // footswitch / power switch

    std::vector<ModuleControls::Control> getControls() const;

    struct ControlValue { float normalised = 0.0f; String text; bool editable = false; };
    ControlValue getControlValue (const ModuleControls::Control&) const;
    /** Text for a value the user is dialling in (before it has been applied). */
    String getControlText (const ModuleControls::Control&, float normalised) const;
    /** Continuous changes are sent to the plugin immediately when the control is bound to a host parameter,
        otherwise only when 'isFinal' is true (the change then goes through the plugin state). */
    /** Returns false if the value was not applied: a control that is set through the plugin's state (slow) only takes
        final values. */
    bool setControlValue (const ModuleControls::Control&, float normalised, bool isFinal);

    /** Applies many values at once: host parameters directly, everything else in ONE state edit (scene changes). */
    void setControlValues (const std::vector<std::pair<ModuleControls::Control, float>>&);

    /** Stable key of a control inside this module ("leadAmp/leadAmpGain"), used by scenes and MIDI mappings. */
    static String keyOf (const ModuleControls::Control& c)  { return c.childTag + "/" + c.attr; }
    /** Finds a control by key - also controls of amp channels that are not selected right now. */
    std::optional<ModuleControls::Control> findControl (const String& key) const;

    /** Scene / stomp on-off. Fast path: pedals with a host "Active" parameter switch inside the plugin (trails
        ring out naturally); everything else is bypassed in the host with a short crossfade (no state reload). */
    /** ringOut: a delay / reverb switched off keeps its tail (spillover) - scene changes and switches, not loads. */
    void setEngaged (bool on, bool ringOut = false);
    bool isEngaged() const;
    void beginGesture (const ModuleControls::Control&);
    void endGesture (const ModuleControls::Control&);

    /** Amp module: amp variants ("cleanAmp" ...), EQ module: the same list chooses which EQ curve is used. */
    StringArray getVariants() const;
    int getSelectedVariant() const;
    void selectVariant (int index);

    /** Turns this instance into another module of the same plugin (instance reuse): new spec, the given state
        (if any), isolation. */
    void adoptModule (const ModuleSpec&, const MemoryBlock& state);
    /** Applies a Neural DSP preset file's values to this instance, then isolates the module (on/off). */
    void applyPreset (const ValueTree& presetAppModel, bool moduleOn);
    /** True while the block is processed by its plugin (not bypassed, not asleep). */
    bool isProcessing() const noexcept                      { return cpuLoad.load() > 0.0005f; }

    int getCabCount() const;
    int getSelectedCab() const;
    void selectCab (int index);

    //==============================================================================
    // Shared instances: neighbouring blocks of the same plugin can run in ONE instance - the plugin's own chain does
    // what several isolated instances did. The host owns the plugin and processes the audio of the whole group; its
    // guests own no plugin, pass their audio through and forward every control to the host's instance.
    // Set up and torn down by ChainEngine (message thread).
    bool isGuest() const noexcept                           { return guest; }
    SlotProcessor* getHost() const noexcept                 { return host; }
    const std::vector<SlotProcessor*>& getGuests() const    { return guests; }
    bool isShared() const noexcept                          { return guest ? host != nullptr : ! guests.empty(); }
    /** Host: takes a guest in - copies the guest's module values into this instance and isolates the group. */
    void attachGuest (SlotProcessor&);
    /** Host: lets a guest go (its module is switched off here; the guest keeps a copy of the state). */
    void detachGuest (SlotProcessor&, bool reisolateNow = true);
    /** Guest from an imported Neural DSP preset: its values come from the preset when it joins its host. */
    void setPendingPreset (const ValueTree& presetAppModel)  { pendingPreset = presetAppModel; }
    /** Drops every group link without touching the plugin (teardown). */
    void dropGroup();
    /** The plugin state this block would save: its own instance's, the host's, or the last one it saw. */
    MemoryBlock getStateSnapshot() const;

    int getAppliedTranspose() const noexcept                { return appliedTranspose; }
    void setTranspose (int semitones);

    /** Re-applies the isolation (everything else off). */
    void reisolate();
    /** Re-applies the isolation if the plugin switched on a section / pedal no block of this instance uses (some
        plugins load their own default preset a moment after they are created). Returns true if it had to. */
    bool reisolateIfDrifted();
    /** For a freshly created module: turns it on/off, transpose 0, every other section off. */
    void isolateModule (bool on)                            { moduleOn = on; appliedTranspose = 0; reisolate(); }

    //==============================================================================
    // Gains, bypass and metering
    void setBypassed (bool b)       { bypassed = b; }
    /** Spillover for scenes: a delay / reverb switched off keeps ringing (silence in, its tail over the dry signal). */
    static inline std::atomic<bool> tailSpillEnabled { true };
    bool isTailing() const          { return tailing.load(); }
    /** Ends a tail that is ringing out: the instance gets another job (reuse, spare, shared). */
    void stopTail()                 { tailing = false; }
    bool isBypassed() const         { return bypassed.load(); }
    void setInputGainDb (float db)  { inGainDb = db; }
    void setOutputGainDb (float db) { outGainDb = db; }
    float getInputGainDb() const    { return inGainDb.load(); }
    float getOutputGainDb() const   { return outGainDb.load(); }

    float getCpuLoad() const        { return cpuLoad.load(); }
    float takeOutputPeak (int channel) { return outPeaks[(size_t) jlimit (0, 1, channel)].exchange (0.0f); }

    /** Message thread: true once if the plugin has sent broken audio (not a number / endless / absurdly loud). Such
        blocks are replaced with the dry signal, so they do not silence or damage everything after them. */
    bool takeBrokenAudio()          { return brokenAudio.load() == 1 && brokenAudio.exchange (2) == 1; }

    std::unique_ptr<XmlElement> createXml() const;

    //==============================================================================
    const String getName() const override                  { return spec.plugin.name + " / " + spec.title(); }
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& l) const override;
    void processBlock (AudioBuffer<float>&, MidiBuffer&) override;
    double getTailLengthSeconds() const override;
    bool acceptsMidi() const override                      { return inner != nullptr && inner->acceptsMidi(); }
    bool producesMidi() const override                     { return false; }
    AudioProcessorEditor* createEditor() override          { return nullptr; }
    bool hasEditor() const override                        { return false; }
    int getNumPrograms() override                          { return 1; }
    int getCurrentProgram() override                       { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override             { return {}; }
    void changeProgramName (int, const String&) override {}
    void getStateInformation (MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

private:
    /** Reads the plugin state, lets 'edit' change the model, writes it back. */
    bool editModel (const std::function<void (XmlElement&)>& edit);
    AudioProcessorParameter* bound (const String& attr) const;
    /** The block that owns the plugin of this block's group (this, the host, or nullptr for a guest without host). */
    SlotProcessor* root() noexcept                          { return guest ? host : this; }
    void forEachInGroup (const std::function<void (SlotProcessor&)>&);
    void shareModel();                                      // model + state copy -> every member of the group
    void updateGroupSleep();
    std::vector<ModuleControls::Control> nativeControls() const;
    XmlElement* nodeFor (const ModuleControls::Control&) const;

    ModuleSpec spec;
    std::unique_ptr<AudioPluginInstance> inner;
    String error;
    MemoryBlock pendingState;     // kept for placeholders
    std::unique_ptr<ParamBinding> binding;
    std::unique_ptr<XmlElement> model;
    bool moduleOn = true;
    int appliedTranspose = 0;

    double tailSecondsForSleep() const;

    bool guest = false;
    ValueTree pendingPreset;
    SlotProcessor* host = nullptr;
    std::vector<SlotProcessor*> guests;
    std::atomic<double> groupTailSeconds { -1.0 };   // host of a group: longest tail of its members

    std::atomic<bool> bypassed { false }, offInside { false };
    std::atomic<int64> sleepCounter { 0 };
    std::atomic<float> inGainDb { 0.0f }, outGainDb { 0.0f };
    std::atomic<float> cpuLoad { 0.0f };
    std::array<std::atomic<float>, 2> outPeaks {};
    float lastIn = 1.0f, lastOut = 1.0f;
    float bypassMix = 0.0f;           // 0 = processed, 1 = dry (crossfaded per block)
    std::atomic<bool> tailing { false };
    std::atomic<int64> tailSamples { 0 };
    void runInner (AudioBuffer<float>&, MidiBuffer&);
    static bool isBroken (const AudioBuffer<float>&) noexcept;
    void noteBrokenAudio() noexcept { int none = 0; brokenAudio.compare_exchange_strong (none, 1); }
    std::atomic<int> brokenAudio { 0 };   // 0 = never, 1 = to be reported, 2 = reported (once per instance)
    AudioBuffer<float> dry;

    // the inner plugin reports latency changes here (any thread); handled on the message thread
    void audioProcessorParameterChanged (AudioProcessor*, int, float) override {}
    // spelled out: AudioProcessor and AudioProcessorListener both bring a ChangeDetails into scope (ambiguous)
    void audioProcessorChanged (AudioProcessor*, const AudioProcessorListener::ChangeDetails&) override;
    void handleAsyncUpdate() override;

    AudioBuffer<float> scratch;
    int innerChannels = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlotProcessor)
};
