#include "Audio/SlotProcessor.h"
#include <cstring>
#include "Modules/NdspModel.h"
#include "UI/ParamText.h"
#include "Audio/Tempo.h"
#include "Plugins/RemoteHost.h"

SlotProcessor::SlotProcessor (const ModuleSpec& s,
                              std::unique_ptr<AudioPluginInstance> pluginInstance,
                              const String& errorText,
                              MemoryBlock savedState)
    : AudioProcessor (BusesProperties().withInput ("In", AudioChannelSet::stereo(), true)
                                       .withOutput ("Out", AudioChannelSet::stereo(), true)),
      spec (s),
      inner (std::move (pluginInstance)),
      error (errorText),
      pendingState (std::move (savedState))
{
    if (inner != nullptr)
    {
        binding = std::make_unique<ParamBinding> (*inner);
        inner->addListener (this);
    }

    refreshModel();
}

SlotProcessor::~SlotProcessor()
{
    if (inner != nullptr)
        inner->removeListener (this);
    cancelPendingUpdate();
}

void SlotProcessor::audioProcessorChanged (AudioProcessor*, const AudioProcessorListener::ChangeDetails& details)
{
    if (details.latencyChanged)
        triggerAsyncUpdate();
}

void SlotProcessor::handleAsyncUpdate()
{
    if (inner == nullptr)
        return;

    const int latency = inner->getLatencySamples();
    if (latency == getLatencySamples())
        return;

    Logger::writeToLog (getName() + ": latency changed to " + String (latency) + " samples");
    setLatencySamples (latency);
    if (onLatencyChanged)
        onLatencyChanged();
}

std::unique_ptr<SlotProcessor> SlotProcessor::makeGuest (const ModuleSpec& s, MemoryBlock state)
{
    auto p = std::make_unique<SlotProcessor> (s, nullptr, String(), std::move (state));
    p->guest = true;
    return p;
}

namespace
{
    /** Value range of a state attribute that has no host parameter (so no range of its own).
        Unknown units -> not editable here (the plugin window still works). */
    struct RangeHint { double min, max; const char* unit; };

    std::optional<RangeHint> unboundRange (const String& attr, double value)
    {
        const auto a = attr.toLowerCase();

        if (a.contains ("band") && ! a.contains ("freq"))  return RangeHint { -12.0, 12.0, " dB" };
        if (a.endsWith ("hpf"))                             return RangeHint { 20.0, 800.0, " Hz" };
        if (a.endsWith ("lpf"))                             return RangeHint { 2000.0, 20000.0, " Hz" };

        for (auto w : { "miclevel", "tweeter", "freq", "time", "tempo", "note", "cut", "predelay", "decay",
                        "type", "attack", "release", "range", "sensitivity", "transpose", "threshold" })
            if (a.contains (w))
                return std::nullopt;

        if (value >= 0.0 && value <= 1.0)
            return RangeHint { 0.0, 1.0, "" };

        return std::nullopt;
    }

    String formatHinted (const RangeHint& h, double v)
    {
        if (String (h.unit).isEmpty())
            return String (v, 2);

        const bool showSign = h.min < 0.0 && v > 0.0;
        return (showSign ? "+" : "") + String (v, std::abs (v) >= 100.0 ? 0 : 1) + h.unit;
    }
}

//==============================================================================
MemoryBlock SlotProcessor::getStateSnapshot() const
{
    MemoryBlock state;

    if (auto* p = getInner())
        p->getStateInformation (state);
    else
        state = pendingState;

    return state;
}

void SlotProcessor::refreshModel()
{
    const auto state = getStateSnapshot();

    if (auto decoded = NdspModel::decode (state))
    {
        model = std::move (decoded->model);
        moduleOn = NdspModel::isModuleOn (*model, spec);

        if (auto* params = NdspModel::parametersOf (*model))
            appliedTranspose = params->getIntAttribute ("transpose", 0);
    }
}

bool SlotProcessor::editModel (const std::function<void (XmlElement&)>& edit)
{
    auto* plugin = getInner();
    if (plugin == nullptr)
        return false;

    MemoryBlock state;
    plugin->getStateInformation (state);

    auto decoded = NdspModel::decode (state);
    if (! decoded)
        return false;

    edit (*decoded->model);

    const auto encoded = NdspModel::encode (*decoded);
    plugin->setStateInformation (encoded.getData(), (int) encoded.getSize());

    model = std::move (decoded->model);
    shareModel();
    return true;
}

void SlotProcessor::reisolate()
{
    auto* r = root();
    if (r == nullptr)
        return;

    // the whole group: every member's module on/off, everything else off
    std::vector<NdspModel::Member> members { { r->spec, r->moduleOn } };
    for (auto* g : r->guests)
        members.push_back ({ g->spec, g->moduleOn });

    const int t = r->appliedTranspose;
    r->editModel ([&] (XmlElement& m) { NdspModel::isolateGroup (m, members, t); });
}

bool SlotProcessor::reisolateIfDrifted()
{
    auto* r = root();
    if (r == nullptr || r->getInner() == nullptr || r->model == nullptr)
        return false;

    MemoryBlock state;
    r->getInner()->getStateInformation (state);
    auto decoded = NdspModel::decode (state);
    if (! decoded)
        return false;

    std::vector<NdspModel::Member> members { { r->spec, r->moduleOn } };
    for (auto* g : r->guests)
        members.push_back ({ g->spec, g->moduleOn });

    if (! NdspModel::othersActive (*decoded->model, members))
        return false;

    reisolate();
    return true;
}

AudioProcessorParameter* SlotProcessor::bound (const String& attr) const
{
    // a whole-section pedal has no switch of its own ("Active" alone): it is switched like a core module
    if (attr.isEmpty() || attr == "Active")
        return nullptr;

    const auto* r = guest ? host : this;
    return r != nullptr && r->binding != nullptr ? r->binding->find (attr) : nullptr;
}

//==============================================================================
void SlotProcessor::forEachInGroup (const std::function<void (SlotProcessor&)>& fn)
{
    auto* r = root();
    if (r == nullptr)
    {
        fn (*this);
        return;
    }

    fn (*r);
    for (auto* g : r->guests)
        fn (*g);
}

void SlotProcessor::shareModel()
{
    if (model == nullptr || ! isShared())
        return;

    forEachInGroup ([this] (SlotProcessor& m)
    {
        if (&m != this)
            m.model = std::make_unique<XmlElement> (*model);
    });
}

void SlotProcessor::updateGroupSleep()
{
    auto* r = root();
    if (r == nullptr)
        return;

    if (r->guests.empty())
    {
        // back on its own: only a pedal switched off inside the plugin sleeps (see setEngaged)
        r->groupTailSeconds = -1.0;
        const bool off = ModuleTypes::isPedal (r->spec.role) && r->bound (r->spec.effectTag + "Active") != nullptr && ! r->moduleOn;
        if (off != r->offInside.load())
        {
            r->sleepCounter = 0;
            r->offInside = off;
        }
        return;
    }

    // a group sleeps only when every member is off (its tails decide when)
    bool allOff = ! r->moduleOn;
    double tail = r->tailSecondsForSleep();
    for (auto* g : r->guests)
    {
        allOff = allOff && ! g->moduleOn;
        tail = jmax (tail, g->tailSecondsForSleep());
    }

    r->groupTailSeconds = tail;
    if (allOff != r->offInside.load())
    {
        r->sleepCounter = 0;
        r->offInside = allOff;
    }
}

void SlotProcessor::attachGuest (SlotProcessor& g)
{
    jassert (! guest && inner != nullptr && &g != this && g.guest);

    if (g.host == this || inner == nullptr)
        return;

    if (g.host != nullptr)
        g.host->detachGuest (g);

    stopTail();
    g.stopTail();

    // a fast host bypass cannot be used inside a group (it would bypass every member): "off" becomes off inside
    for (auto* s : { this, &g })
        if (s->bypassed.load())
        {
            s->bypassed = false;
            s->moduleOn = false;
        }

    g.host = this;
    guests.push_back (&g);
    g.offInside = false;
    g.sleepCounter = 0;

    bool groupHasAmp = spec.role == ModuleRole::amp;
    for (auto* m : guests)
        groupHasAmp = groupHasAmp || m->spec.role == ModuleRole::amp;

    std::vector<NdspModel::Member> members { { spec, moduleOn } };
    for (auto* m : guests)
        members.push_back ({ m->spec, m->moduleOn });

    // the guest's own values (from its earlier instance or host) move into this instance, then the group is isolated
    std::unique_ptr<XmlElement> source;
    if (g.pendingPreset.isValid() && model != nullptr)
    {
        // imported preset: the guest's module (and the amp's doubler) as the preset has them
        source = std::make_unique<XmlElement> (*model);
        NdspModel::applyPreset (*source, g.pendingPreset);
        g.pendingPreset = {};
    }
    else if (g.model != nullptr)
    {
        source = std::make_unique<XmlElement> (*g.model);
    }

    const int t = appliedTranspose;
    editModel ([&] (XmlElement& m)
    {
        if (source != nullptr)
            NdspModel::copyModule (m, *source, g.spec, ! groupHasAmp);
        NdspModel::isolateGroup (m, members, t);
    });

    updateGroupSleep();
}

void SlotProcessor::detachGuest (SlotProcessor& g, bool reisolateNow)
{
    auto it = std::find (guests.begin(), guests.end(), &g);
    if (it == guests.end())
        return;

    // the guest keeps the shared state (its module still in it, on or off) so it can get an instance of its own
    g.pendingState = getStateSnapshot();
    guests.erase (it);
    g.host = nullptr;

    if (reisolateNow)
        reisolate();

    updateGroupSleep();
}

void SlotProcessor::dropGroup()
{
    if (guest)
    {
        if (host != nullptr)
        {
            pendingState = host->getStateSnapshot();
            auto& list = host->guests;
            list.erase (std::remove (list.begin(), list.end(), this), list.end());
            host = nullptr;
        }
        return;
    }

    if (! guests.empty())
    {
        const auto state = getStateSnapshot();
        for (auto* g : guests)
        {
            g->pendingState = state;
            g->host = nullptr;
        }
        guests.clear();
    }

    groupTailSeconds = -1.0;
}

std::vector<ModuleControls::Control> SlotProcessor::nativeControls() const
{
    std::vector<ModuleControls::Control> out;
    auto* plugin = getInner();
    if (plugin == nullptr)
        return out;

    for (auto* p : plugin->getParameters())
    {
        ModuleControls::Control c;
        c.childTag = "@native";
        c.attr = p->getName (64);
        c.label = c.attr;
        c.isToggle = p->isBoolean();
        c.priority = (int) out.size();
        out.push_back (c);
    }

    return out;
}

XmlElement* SlotProcessor::nodeFor (const ModuleControls::Control& c) const
{
    if (model == nullptr)
        return nullptr;

    return ModuleControls::nodeOf (*model, spec, c.childTag);
}

//==============================================================================
void SlotProcessor::setModuleOn (bool on)
{
    moduleOn = on;

    if (ModuleTypes::isPedal (spec.role))
    {
        if (auto* p = bound (spec.effectTag + "Active"))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (on ? 1.0f : 0.0f);
            p->endChangeGesture();

            if (model != nullptr)
                NdspModel::setModuleOn (*model, spec, on);
            shareModel();
            return;
        }
    }

    if (! editModel ([this, on] (XmlElement& m) { NdspModel::setModuleOn (m, spec, on); }))
        setBypassed (! on);   // placeholder / unsupported / built-in block: bypass the instance
}

std::vector<ModuleControls::Control> SlotProcessor::getControls() const
{
    if (model == nullptr)
        return spec.isNative() ? nativeControls() : std::vector<ModuleControls::Control>();

    return ModuleControls::list (*model, spec);
}

SlotProcessor::ControlValue SlotProcessor::getControlValue (const ModuleControls::Control& c) const
{
    ControlValue v;

    if (auto* p = bound (c.attr))
    {
        v.normalised = p->getValue();
        v.text = c.isToggle ? String (v.normalised > 0.5f ? "ON" : "OFF") : ParamText::format (*p, v.normalised);
        v.editable = true;
        return v;
    }

    if (auto* node = nodeFor (c))
    {
        const auto raw = node->getStringAttribute (c.attr);

        if (c.isToggle)
        {
            v.normalised = raw == "true" ? 1.0f : 0.0f;
            v.text = raw == "true" ? "ON" : "OFF";
            v.editable = getInner() != nullptr;
        }
        else
        {
            const auto d = raw.getDoubleValue();

            if (auto hint = unboundRange (c.attr, d))
            {
                v.normalised = (float) jlimit (0.0, 1.0, (d - hint->min) / (hint->max - hint->min));
                v.text = formatHinted (*hint, d);
                v.editable = getInner() != nullptr;
            }
            else
            {
                v.normalised = (float) jlimit (0.0, 1.0, d);
                v.text = String (d, std::abs (d) >= 100.0 ? 0 : 2);
                v.editable = false;   // unknown range: use the plugin window
            }
        }
    }

    return v;
}

String SlotProcessor::getControlText (const ModuleControls::Control& c, float normalised) const
{
    if (c.isToggle)
        return normalised > 0.5f ? "ON" : "OFF";

    if (auto* p = bound (c.attr))
        return ParamText::format (*p, normalised);

    if (auto* node = nodeFor (c))
        if (auto hint = unboundRange (c.attr, node->getStringAttribute (c.attr).getDoubleValue()))
            return formatHinted (*hint, hint->min + normalised * (hint->max - hint->min));

    return String (normalised, 2);
}

bool SlotProcessor::setControlValue (const ModuleControls::Control& c, float normalised, bool isFinal)
{
    if (auto* p = bound (c.attr))
    {
        p->setValueNotifyingHost (c.isToggle ? (normalised > 0.5f ? 1.0f : 0.0f) : normalised);
        return true;
    }

    if (! isFinal)
        return false;

    editModel ([&] (XmlElement& m)
    {
        auto* node = ModuleControls::nodeOf (m, spec, c.childTag);
        if (node == nullptr)
            return;

        if (c.isToggle)
        {
            node->setAttribute (c.attr, normalised > 0.5f ? "true" : "false");
        }
        else if (auto hint = unboundRange (c.attr, node->getStringAttribute (c.attr).getDoubleValue()))
        {
            node->setAttribute (c.attr, String (hint->min + normalised * (hint->max - hint->min), 4));
        }
    });
    return true;
}

void SlotProcessor::setControlValues (const std::vector<std::pair<ModuleControls::Control, float>>& values)
{
    std::vector<std::pair<ModuleControls::Control, float>> viaState;

    for (auto& [c, v] : values)
    {
        if (auto* p = bound (c.attr))
            p->setValueNotifyingHost (c.isToggle ? (v > 0.5f ? 1.0f : 0.0f) : v);
        else
            viaState.push_back ({ c, v });
    }

    if (viaState.empty())
        return;

    editModel ([&] (XmlElement& m)
    {
        for (auto& [c, v] : viaState)
        {
            auto* node = ModuleControls::nodeOf (m, spec, c.childTag);
            if (node == nullptr)
                continue;

            if (c.isToggle)
                node->setAttribute (c.attr, v > 0.5f ? "true" : "false");
            else if (auto hint = unboundRange (c.attr, node->getStringAttribute (c.attr).getDoubleValue()))
                node->setAttribute (c.attr, String (hint->min + v * (hint->max - hint->min), 4));
        }
    });
}

std::optional<ModuleControls::Control> SlotProcessor::findControl (const String& key) const
{
    for (auto& c : getControls())
        if (keyOf (c) == key)
            return c;

    // a control of an amp channel that is not selected: build it from the model
    if (model == nullptr)
        return std::nullopt;

    ModuleControls::Control c;
    c.childTag = key.upToFirstOccurrenceOf ("/", false, false);
    c.attr = key.fromFirstOccurrenceOf ("/", false, false);

    auto* node = ModuleControls::nodeOf (*model, spec, c.childTag);
    if (node == nullptr || ! node->hasAttribute (c.attr))
        return std::nullopt;

    c.label = ModuleTypes::humanise (c.attr);
    c.isToggle = NdspModel::isBooleanValue (node->getStringAttribute (c.attr));
    return c;
}

void SlotProcessor::setEngaged (bool on, bool ringOut)
{
    // spillover: a delay / reverb with its own instance keeps running with silence in, so its tail rings out over the
    // dry signal (scene changes, footswitches); it stops once the tail is over
    const bool ringing = spec.effectType == "delay" || spec.effectType == "reverb";
    if (! on && ringOut && ringing && ! isShared() && inner != nullptr && tailSpillEnabled.load() && isEngaged())
    {
        tailSamples = 0;
        tailing = true;
        setBypassed (true);
        return;
    }
    tailing = false;

    if (isShared())
    {
        // one plugin for several blocks: on/off always switches inside it (a host bypass would bypass the group)
        setBypassed (false);
        if (on != moduleOn)
            setModuleOn (on);
        updateGroupSleep();
        return;
    }

    if (ModuleTypes::isPedal (spec.role) && bound (spec.effectTag + "Active") != nullptr)
    {
        // switched inside the plugin, so trails ring out; once they have, the instance goes to sleep (no CPU)
        setBypassed (false);
        if (on != moduleOn)
            setModuleOn (on);
        sleepCounter = 0;
        offInside = ! on;
        return;
    }

    if (on && ! moduleOn)
        setModuleOn (true);   // rare: the module was saved switched off inside the plugin

    setBypassed (! on);
}

bool SlotProcessor::isEngaged() const
{
    return moduleOn && ! bypassed.load();
}

void SlotProcessor::beginGesture (const ModuleControls::Control& c)
{
    if (auto* p = bound (c.attr))
        p->beginChangeGesture();
}

void SlotProcessor::endGesture (const ModuleControls::Control& c)
{
    if (auto* p = bound (c.attr))
        p->endChangeGesture();
}

StringArray SlotProcessor::getVariants() const
{
    if (model == nullptr || ! (spec.role == ModuleRole::amp || spec.role == ModuleRole::eq))
        return {};

    if (spec.role == ModuleRole::amp)
        return NdspModel::ampVariants (*model);

    // EQ: the EQ curve follows the amp selection inside this instance; offer the EQ variants that exist
    StringArray eqs;
    const auto amps = NdspModel::ampVariants (*model);
    for (auto& amp : amps)
    {
        const auto prefix = amp.endsWithIgnoreCase ("Amp") ? amp.dropLastCharacters (3) : amp;
        if (NdspModel::childOf (*model, spec.sectionTag, prefix + "EQ") != nullptr)
            eqs.add (prefix + "EQ");
        else
            eqs.add ({});   // keep indexes aligned with selectedAmp
    }

    eqs.removeEmptyStrings (false);
    return eqs.size() > 1 ? amps : StringArray();
}

int SlotProcessor::getSelectedVariant() const
{
    return model != nullptr ? NdspModel::selectedAmp (*model) : 0;
}

void SlotProcessor::selectVariant (int index)
{
    if (index == getSelectedVariant())
        return;

    if (auto* p = bound ("selectedAmp"))
    {
        const int steps = jmax (2, p->getNumSteps());
        p->setValueNotifyingHost ((float) index / (float) (steps - 1));
        if (model != nullptr)
            model->setAttribute ("selectedAmp", index);
        shareModel();
        return;
    }

    editModel ([index] (XmlElement& m) { m.setAttribute ("selectedAmp", index); });
}

int SlotProcessor::getCabCount() const
{
    return model != nullptr ? NdspModel::cabCount (*model, spec.sectionTag) : 1;
}

int SlotProcessor::getSelectedCab() const
{
    return model != nullptr ? model->getIntAttribute ("selectedCab", 0) : 0;
}

void SlotProcessor::selectCab (int index)
{
    if (index == getSelectedCab())
        return;

    // Like the amp channel: the plugin follows its own host parameter if it has one - a state edit alone can be
    // overruled by the parameter's value, which is why cab changes could go unheard.
    if (auto* p = bound ("selectedCab"))
    {
        const int steps = jmax (2, p->getNumSteps());
        p->beginChangeGesture();
        p->setValueNotifyingHost ((float) index / (float) (steps - 1));
        p->endChangeGesture();
        if (model != nullptr)
            model->setAttribute ("selectedCab", index);
        shareModel();
        Logger::writeToLog (spec.plugin.name + ": cab " + String (index + 1) + " via host parameter");
        return;
    }

    editModel ([index] (XmlElement& m) { m.setAttribute ("selectedCab", index); });
    Logger::writeToLog (spec.plugin.name + ": cab " + String (index + 1) + " via plugin state (now "
                        + String (getSelectedCab() + 1) + ")");
}

void SlotProcessor::adoptModule (const ModuleSpec& newSpec, const MemoryBlock& state)
{
    spec = newSpec;

    if (inner != nullptr && state.getSize() > 0)
        inner->setStateInformation (state.getData(), (int) state.getSize());

    refreshModel();
    stopTail();
    sleepCounter = 0;
    offInside = false;

    if (model != nullptr)
        isolateModule (state.getSize() > 0 ? isModuleOn() : true);

    setBypassed (false);
}

void SlotProcessor::applyPreset (const ValueTree& presetAppModel, bool on)
{
    editModel ([&] (XmlElement& m)
    {
        NdspModel::applyPreset (m, presetAppModel);

        // the preset's input / output gain becomes the block's own gain (see ChainEngine::importPluginPreset)
        if (auto* params = NdspModel::parametersOf (m))
        {
            if (params->hasAttribute ("inputGain"))  params->setAttribute ("inputGain", 0);
            if (params->hasAttribute ("outputGain")) params->setAttribute ("outputGain", 0);
        }
    });

    isolateModule (on);
}

double SlotProcessor::tailSecondsForSleep() const
{
    const auto t = spec.effectType;
    if (t == "delay" || t == "reverb")                                   return 8.0;
    if (t == "chorus" || t == "flanger" || t == "phaser" || t == "tremolo") return 0.5;
    return 0.2;
}

void SlotProcessor::setTranspose (int semitones)
{
    // transpose is one global setting of the plugin: in a group it belongs to the host
    if (guest || semitones == appliedTranspose || inner == nullptr)
        return;

    if (auto* p = bound ("transpose"))
    {
        // find the normalised value whose text reads as the wanted number of semitones
        float best = p->getValueForText (String (semitones));
        const int steps = p->getNumSteps();

        if (steps > 1 && steps <= 200)
            for (int i = 0; i < steps; ++i)
            {
                const float v = (float) i / (float) (steps - 1);
                if (p->getText (v, 16).retainCharacters ("-0123456789").getIntValue() == semitones)
                {
                    best = v;
                    break;
                }
            }

        p->beginChangeGesture();
        p->setValueNotifyingHost (best);
        p->endChangeGesture();
        appliedTranspose = semitones;
        return;
    }

    if (editModel ([semitones] (XmlElement& m)
                   {
                       if (auto* params = NdspModel::parametersOf (m))
                           params->setAttribute ("transpose", semitones);
                   }))
        appliedTranspose = semitones;
}

//==============================================================================
bool SlotProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void SlotProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    lastIn = lastOut = 1.0f;

    if (inner != nullptr)
    {
        auto layout = inner->getBusesLayout();
        if (inner->getBusCount (true) > 0)   layout.getMainInputChannelSet()  = AudioChannelSet::stereo();
        if (inner->getBusCount (false) > 0)  layout.getMainOutputChannelSet() = AudioChannelSet::stereo();
        if (! inner->setBusesLayout (layout))
            Logger::writeToLog (spec.plugin.name + ": plugin does not accept a stereo layout, using its native layout");

        inner->setRateAndBufferSizeDetails (sampleRate, samplesPerBlock);
        inner->prepareToPlay (sampleRate, samplesPerBlock);

        innerChannels = jmax (1, inner->getTotalNumInputChannels(), inner->getTotalNumOutputChannels());
        setLatencySamples (inner->getLatencySamples());
    }
    else
    {
        innerChannels = 2;
        setLatencySamples (0);
    }

    scratch.setSize (jmax (2, innerChannels), samplesPerBlock, false, true, true);
    dry.setSize (2, samplesPerBlock, false, true, true);
    bypassMix = bypassed.load() ? 1.0f : 0.0f;
}

void SlotProcessor::releaseResources()
{
    if (inner != nullptr)
        inner->releaseResources();
}

double SlotProcessor::getTailLengthSeconds() const
{
    return inner != nullptr ? inner->getTailLengthSeconds() : 0.0;
}

void SlotProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();

    const float gIn = Decibels::decibelsToGain (inGainDb.load());
    buffer.applyGainRamp (0, n, lastIn, gIn);
    lastIn = gIn;

    // a pedal switched off inside the plugin sleeps once its tail has rung out
    bool asleep = false;
    if (offInside.load())
    {
        const double tail = groupTailSeconds.load() >= 0.0 ? groupTailSeconds.load() : tailSecondsForSleep();
        asleep = sleepCounter.load() >= (int64) (tail * jmax (1.0, getSampleRate()));
        sleepCounter.fetch_add (n);
    }

    const float target = (inner == nullptr || bypassed.load() || asleep) ? 1.0f : 0.0f;

    if (tailing.load() && inner != nullptr)
    {
        // switched off with spillover: the dry signal passes, the plugin hears silence and its tail is added
        dry.setSize (buffer.getNumChannels(), n, false, false, true);
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            dry.copyFrom (c, 0, buffer, c, 0, n);
        buffer.clear();
        runInner (buffer, midi);
        if (isBroken (buffer))
        {
            buffer.clear();
            noteBrokenAudio();
        }
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            buffer.addFrom (c, 0, dry, c, 0, n);
        bypassMix = 1.0f;

        if (tailSamples.fetch_add (n) + n >= (int64) (tailSecondsForSleep() * jmax (1.0, getSampleRate())))
            tailing = false;
    }
    else if (inner != nullptr && ! (bypassMix >= 1.0f && target >= 1.0f))
    {
        const bool fading = bypassMix != target || bypassMix > 0.0f;
        dry.setSize (buffer.getNumChannels(), n, false, false, true);   // for the fade, or if the plugin fails
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            dry.copyFrom (c, 0, buffer, c, 0, n);

        const auto t0 = Time::getHighResolutionTicks();
        runInner (buffer, midi);

        const double elapsed = Time::highResolutionTicksToSeconds (Time::getHighResolutionTicks() - t0);
        const double budget = (double) n / jmax (1.0, getSampleRate());
        cpuLoad.store (cpuLoad.load() * 0.9f + (float) (elapsed / budget) * 0.1f);

        if (isBroken (buffer))
        {
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.copyFrom (c, 0, dry, c, 0, n);
            noteBrokenAudio();
        }

        if (fading)
        {
            // ~10 ms crossfade between processed and dry
            const float step = (float) (n / jmax (1.0, getSampleRate() * 0.010));
            const float next = target > bypassMix ? jmin (target, bypassMix + step) : jmax (target, bypassMix - step);

            for (int c = 0; c < buffer.getNumChannels(); ++c)
            {
                buffer.applyGainRamp (c, 0, n, 1.0f - bypassMix, 1.0f - next);
                buffer.addFromWithRamp (c, 0, dry.getReadPointer (c), n, bypassMix, next);
            }

            bypassMix = next;
        }
    }
    else
    {
        bypassMix = target;
        cpuLoad.store (cpuLoad.load() * 0.9f);
    }

    const float gOut = Decibels::decibelsToGain (outGainDb.load());
    buffer.applyGainRamp (0, n, lastOut, gOut);
    lastOut = gOut;

    for (int c = 0; c < jmin (2, buffer.getNumChannels()); ++c)
    {
        const float m = buffer.getMagnitude (c, 0, n);
        if (m > outPeaks[(size_t) c].load())
            outPeaks[(size_t) c].store (m);
    }
}

bool SlotProcessor::isBroken (const AudioBuffer<float>& buffer) noexcept
{
    // compares the bits: infinity and NaN are above every normal number, and no compiler setting can optimise it away
    static constexpr uint32 limit = 0x49742400;   // 1.0e6f (+120 dBFS)
    uint32 highest = 0;
    for (int c = 0; c < buffer.getNumChannels(); ++c)
    {
        const float* data = buffer.getReadPointer (c);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            uint32 bits;
            std::memcpy (&bits, data + i, sizeof (bits));
            bits &= 0x7fffffffu;
            highest = bits > highest ? bits : highest;
        }
    }
    return highest >= limit;
}

void SlotProcessor::runInner (AudioBuffer<float>& buffer, MidiBuffer& midi)
{
    const int n = buffer.getNumSamples();
    inner->setPlayHead (&Tempo::get());

    if (innerChannels == buffer.getNumChannels())
    {
        inner->processBlock (buffer, midi);
        return;
    }

    const int numIn = buffer.getNumChannels();
    scratch.setSize (jmax (2, innerChannels), n, false, false, true);
    scratch.clear();

    for (int c = 0; c < jmin (numIn, innerChannels); ++c)
        scratch.copyFrom (c, 0, buffer, c, 0, n);

    AudioBuffer<float> view (scratch.getArrayOfWritePointers(), innerChannels, n);
    inner->processBlock (view, midi);

    for (int c = 0; c < numIn; ++c)
        buffer.copyFrom (c, 0, scratch, jmin (c, innerChannels - 1), 0, n);
}

std::unique_ptr<XmlElement> SlotProcessor::createXml() const
{
    auto xml = spec.createXml();
    xml->setAttribute ("inGainDb", (double) getInputGainDb());
    xml->setAttribute ("outGainDb", (double) getOutputGainDb());

    xml->setAttribute ("state", getStateSnapshot().toBase64Encoding());
    return xml;
}

bool SlotProcessor::isInstanceDead() const
{
    return inner != nullptr && RemoteHost::isDeadInstance (inner.get());
}
