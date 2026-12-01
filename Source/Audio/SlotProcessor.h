#pragma once
#include "Common.h"

/** One slot of the chain. Wraps a hosted plugin and adds input/output gain, bypass and CPU metering.
    If the plugin could not be loaded (missing file, failed load, license problem) the slot stays in the
    chain as a pass-through placeholder: it keeps the plugin's description and saved state, so saving the
    chain again does not lose them. */
class SlotProcessor final : public AudioProcessor
{
public:
    SlotProcessor (const PluginDescription& d,
                   std::unique_ptr<AudioPluginInstance> pluginInstance,
                   const String& errorText,
                   MemoryBlock savedState);

    AudioPluginInstance* getInner() const noexcept          { return inner.get(); }
    const PluginDescription& getDescription() const noexcept { return desc; }
    bool isPlaceholder() const noexcept                     { return inner == nullptr; }
    const String& getErrorText() const noexcept             { return error; }

    void setBypassed (bool b)       { bypassed = b; }
    bool isBypassed() const         { return bypassed.load(); }
    void setInputGainDb (float db)  { inGainDb = db; }
    void setOutputGainDb (float db) { outGainDb = db; }
    float getInputGainDb() const    { return inGainDb.load(); }
    float getOutputGainDb() const   { return outGainDb.load(); }

    /** Smoothed fraction of the audio-callback budget used by this plugin (0..1+). */
    float getCpuLoad() const        { return cpuLoad.load(); }

    /** Output peak (linear) since the last call; resets it. */
    float takeOutputPeak (int channel) { return outPeaks[(size_t) jlimit (0, 1, channel)].exchange (0.0f); }

    //==========================================================================
    // Knobs shown on this slot's card in the chain view. Message thread only.
    using KnobRef = std::pair<int, String>;   // parameter index + name (the name guards against reordered parameters)
    static constexpr int maxCardParams = 12;

    const std::vector<int>& getCardParams() const noexcept     { return cardParams; }
    void setCardParams (std::vector<int> indices);
    /** Applies a saved selection; entries that no longer match the plugin are re-found by name or dropped. */
    void restoreCardParams (const std::vector<KnobRef>& saved);
    /** Picks the most useful-looking parameters (gain, bass, mid, treble, presence, master ...). */
    void autoPickCardParams();
    /** Placeholders keep the saved selection so re-saving the chain does not lose it. */
    void setPendingKnobs (std::vector<KnobRef> k)              { pendingKnobs = std::move (k); }

    /** Serialises description, bypass, gains and plugin state. Message thread only. */
    std::unique_ptr<XmlElement> createXml() const;

    // AudioProcessor
    const String getName() const override                  { return desc.name; }
    void prepareToPlay (double sampleRate, int blockSize) override;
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
    PluginDescription desc;
    std::unique_ptr<AudioPluginInstance> inner;
    String error;
    MemoryBlock pendingState;   // kept for placeholders
    std::vector<KnobRef> pendingKnobs;
    std::vector<int> cardParams;
    std::array<std::atomic<float>, 2> outPeaks {};

    std::atomic<bool> bypassed { false };
    std::atomic<float> inGainDb { 0.0f }, outGainDb { 0.0f };
    std::atomic<float> cpuLoad { 0.0f };
    float lastIn = 1.0f, lastOut = 1.0f;

    AudioBuffer<float> scratch;
    int innerChannels = 2;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SlotProcessor)
};
