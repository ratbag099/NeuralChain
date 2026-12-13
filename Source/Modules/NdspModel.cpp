#include "Modules/NdspModel.h"

namespace NdspModel
{
    namespace
    {
        constexpr uint32 juceXmlMagic = 0x21324356;   // "VC2!", AudioProcessor::copyXmlToBinary

        /** Children live inside a <subModels> element; fall back to direct children. */
        template <typename Fn>
        void forEachKid (XmlElement& e, Fn&& fn)
        {
            if (auto* sub = e.getChildByName ("subModels"))
            {
                for (auto* k : sub->getChildIterator())
                    fn (*k);
            }
            else
            {
                for (auto* k : e.getChildIterator())
                    fn (*k);
            }
        }

        XmlElement* findKid (XmlElement& e, const String& tag)
        {
            XmlElement* found = nullptr;
            forEachKid (e, [&] (XmlElement& k) { if (found == nullptr && k.hasTagName (tag)) found = &k; });
            return found;
        }

        StringArray attributeNames (const XmlElement& e, const String& except1 = {}, const String& except2 = {})
        {
            StringArray names;
            for (int i = 0; i < e.getNumAttributes(); ++i)
            {
                const auto n = e.getAttributeName (i);
                if (n != except1 && n != except2)
                    names.add (n);
            }
            return names;
        }

        void setBool (XmlElement& e, const String& attr, bool value)
        {
            e.setAttribute (attr, value ? "true" : "false");
        }
    }

    //==============================================================================
    std::optional<DecodedState> decode (const MemoryBlock& pluginState)
    {
        DecodedState d;
        d.outer = AudioProcessor::getXmlFromBinary (pluginState.getData(), (int) pluginState.getSize());

        if (d.outer == nullptr || ! d.outer->hasTagName ("VST3PluginState"))
            return std::nullopt;

        auto* comp = d.outer->getChildByName ("IComponent");
        if (comp == nullptr || ! d.component.fromBase64Encoding (comp->getAllSubText().trim()))
            return std::nullopt;

        if (d.component.getSize() < 9)
            return std::nullopt;

        auto* bytes = static_cast<const uint8*> (d.component.getData());
        if (ByteOrder::littleEndianInt (bytes) != juceXmlMagic)
            return std::nullopt;

        d.innerSize = (int) ByteOrder::littleEndianInt (bytes + 4);
        if (d.innerSize <= 0 || 8 + (size_t) d.innerSize > d.component.getSize())
            return std::nullopt;

        d.model = parseXML (String::fromUTF8 (reinterpret_cast<const char*> (bytes + 8), d.innerSize));

        if (d.model == nullptr || ! d.model->hasTagName ("appModel") || parametersOf (*d.model) == nullptr)
            return std::nullopt;

        return d;
    }

    MemoryBlock encode (const DecodedState& d)
    {
        // New inner chunk: [magic][size][xml text] + the original tail (null terminator + JUCE private data)
        MemoryBlock inner;
        AudioProcessor::copyXmlToBinary (*d.model, inner);   // ends with a 0 byte that the original tail also has

        MemoryBlock comp;
        comp.append (inner.getData(), inner.getSize() - 1);

        const auto tailStart = (size_t) (8 + d.innerSize);
        comp.append (static_cast<const char*> (d.component.getData()) + tailStart, d.component.getSize() - tailStart);

        XmlElement outer (*d.outer);
        if (auto* c = outer.getChildByName ("IComponent"))
        {
            c->deleteAllTextElements();
            c->addTextElement (comp.toBase64Encoding());
        }

        MemoryBlock result;
        AudioProcessor::copyXmlToBinary (outer, result);
        return result;
    }

    //==============================================================================
    std::optional<ModuleRole> classifySection (const String& tag)
    {
        const auto t = tag.toLowerCase();

        // careful: every section tag ends in "Parameters", which contains "meter"
        if (t.startsWith ("tuner") || t.startsWith ("metronome")
            || t.startsWith ("midi") || t.startsWith ("meters") || t.startsWith ("preset"))
            return std::nullopt;

        // sections that are one pedal on their own: the volume pedal (Petrucci X, listed between amp and post-FX),
        // octaver / pitch-shift sections (e.g. Gojira X's)
        if (t.startsWith ("volume"))                                          return ModuleRole::post;
        if (t.contains ("octav") || t.contains ("pitch") || t.contains ("whammy") || t.contains ("harmoni")
            || t.contains ("shifter"))
            return ModuleRole::pre;

        if (t.contains ("postfx") || t == "fxparameters")                     return ModuleRole::post;
        if (t.contains ("prefx") || t.contains ("pedal") || t.contains ("wahcomp") || t.contains ("stomp"))
            return ModuleRole::pre;
        if (t.contains ("cab"))                                               return ModuleRole::cab;
        if (t.contains ("eq"))                                                return ModuleRole::eq;
        if (t.contains ("amp"))                                               return ModuleRole::amp;   // ampParameters, preampParameters
        return std::nullopt;
    }

    XmlElement* parametersOf (XmlElement& appModel)
    {
        return findKid (appModel, "parameters");
    }

    XmlElement* sectionOf (XmlElement& appModel, const String& sectionTag)
    {
        auto* p = parametersOf (appModel);
        return p != nullptr ? findKid (*p, sectionTag) : nullptr;
    }

    XmlElement* childOf (XmlElement& appModel, const String& sectionTag, const String& childTag)
    {
        auto* s = sectionOf (appModel, sectionTag);
        return s != nullptr ? findKid (*s, childTag) : nullptr;
    }

    std::vector<XmlElement*> kidsOf (XmlElement& section)
    {
        std::vector<XmlElement*> out;
        forEachKid (section, [&] (XmlElement& k) { out.push_back (&k); });
        return out;
    }

    const Section* Info::findSection (const String& tag) const
    {
        for (auto& s : sections)
            if (s.tag == tag)
                return &s;
        return nullptr;
    }

    Info analyse (const XmlElement& appModelIn)
    {
        Info info;
        auto& appModel = const_cast<XmlElement&> (appModelIn);   // read only
        auto* params = parametersOf (appModel);

        if (params == nullptr)
            return info;

        forEachKid (*params, [&] (XmlElement& s)
        {
            if (! s.hasAttribute ("sectionActive"))
                return;

            Section sec;
            sec.tag = s.getTagName();
            sec.role = classifySection (sec.tag);
            sec.attrs = attributeNames (s, "sectionActive");

            forEachKid (s, [&] (XmlElement& c)
            {
                Child child;
                child.tag = c.getTagName();

                if (c.hasAttribute (child.tag + "Active"))
                    child.activeAttr = child.tag + "Active";

                child.attrs = attributeNames (c, child.activeAttr);

                if (sec.role && ModuleTypes::isPedal (*sec.role))
                {
                    if (child.activeAttr.isEmpty())
                        return;   // not a switchable effect

                    child.type = ModuleTypes::canonicalEffectType (child.tag);
                }

                sec.children.push_back (std::move (child));
            });

            // a pedal section without switchable pedals inside is one pedal itself (volume, octaver, pitch)
            if (sec.role && ModuleTypes::isPedal (*sec.role) && sec.children.empty())
            {
                sec.whole = true;
                sec.type = ModuleTypes::canonicalEffectType (sec.tag.upToLastOccurrenceOf ("Parameters", false, false));
            }

            info.sections.push_back (std::move (sec));
        });

        for (auto& s : info.sections)
            if (s.role.has_value())
                info.supported = true;

        return info;
    }

    //==============================================================================
    bool isolate (XmlElement& appModel, const ModuleSpec& spec, bool moduleOn, int transposeSemitones)
    {
        return isolateGroup (appModel, { Member { spec, moduleOn } }, transposeSemitones);
    }

    bool isolateGroup (XmlElement& appModel, const std::vector<Member>& members, int transposeSemitones)
    {
        auto* params = parametersOf (appModel);
        if (params == nullptr)
            return false;

        const bool hasAmp = std::any_of (members.begin(), members.end(), [] (auto& m) { return m.spec.role == ModuleRole::amp; });

        if (params->hasAttribute ("gateActive"))     setBool (*params, "gateActive", false);
        if (params->hasAttribute ("doublerActive") && ! hasAmp)
            setBool (*params, "doublerActive", false);
        if (params->hasAttribute ("transpose"))      params->setAttribute ("transpose", transposeSemitones);

        int found = 0;

        forEachKid (*params, [&] (XmlElement& s)
        {
            if (! s.hasAttribute ("sectionActive") || ! classifySection (s.getTagName()).has_value())
                return;

            const auto tag = s.getTagName();
            const Member* core = nullptr;
            bool hasPedal = false;

            for (auto& m : members)
                if (m.spec.sectionTag == tag)
                {
                    if (ModuleTypes::isCore (m.spec.role) || m.spec.isWholeSection()) core = &m;
                    else                                                              hasPedal = true;
                }

            if (core != nullptr)
            {
                setBool (s, "sectionActive", core->on);
                ++found;
                return;
            }

            if (! hasPedal)
            {
                setBool (s, "sectionActive", false);
                return;
            }

            setBool (s, "sectionActive", true);

            forEachKid (s, [&] (XmlElement& c)
            {
                const auto active = c.getTagName() + "Active";
                if (! c.hasAttribute (active))
                    return;

                bool on = false;
                for (auto& m : members)
                    if (m.spec.sectionTag == tag && m.spec.effectTag == c.getTagName())
                    {
                        on = m.on;
                        ++found;
                    }

                setBool (c, active, on);
            });
        });

        return found >= (int) members.size();
    }

    bool othersActive (const XmlElement& appModelIn, const std::vector<Member>& members)
    {
        auto& appModel = const_cast<XmlElement&> (appModelIn);   // read only
        auto* params = parametersOf (appModel);
        if (params == nullptr)
            return false;

        bool any = false;
        forEachKid (*params, [&] (XmlElement& s)
        {
            if (any || ! s.hasAttribute ("sectionActive") || ! classifySection (s.getTagName()).has_value())
                return;

            const auto tag = s.getTagName();
            bool core = false, pedal = false;
            for (auto& m : members)
                if (m.spec.sectionTag == tag)
                {
                    if (ModuleTypes::isCore (m.spec.role) || m.spec.isWholeSection()) core = true;
                    else                                                              pedal = true;
                }

            if (core)
                return;   // a member's own section: its on / off is the block's

            if (! pedal)
            {
                any = s.getBoolAttribute ("sectionActive");
                return;
            }

            forEachKid (s, [&] (XmlElement& c)
            {
                const auto active = c.getTagName() + "Active";
                if (any || ! c.hasAttribute (active) || ! c.getBoolAttribute (active))
                    return;

                bool member = false;
                for (auto& m : members)
                    member = member || (m.spec.sectionTag == tag && m.spec.effectTag == c.getTagName());
                any = ! member;
            });
        });

        return any;
    }

    namespace
    {
        void copyDeep (XmlElement& dest, const XmlElement& src, const StringArray& skipAttrs)
        {
            for (int i = 0; i < src.getNumAttributes(); ++i)
                if (! skipAttrs.contains (src.getAttributeName (i)))
                    dest.setAttribute (src.getAttributeName (i), src.getAttributeValue (i));

            for (auto* sk : const_cast<XmlElement&> (src).getChildIterator())
                if (auto* dk = dest.getChildByName (sk->getTagName()))
                    copyDeep (*dk, *sk, {});
        }
    }

    void copyModule (XmlElement& dest, XmlElement& src, const ModuleSpec& spec, bool eqTakesChannel)
    {
        auto* ds = sectionOf (dest, spec.sectionTag);
        auto* ss = sectionOf (src, spec.sectionTag);
        if (ds == nullptr || ss == nullptr)
            return;

        if (ModuleTypes::isCore (spec.role) || spec.isWholeSection())
        {
            copyDeep (*ds, *ss, { "sectionActive" });

            if (spec.role == ModuleRole::amp || (spec.role == ModuleRole::eq && eqTakesChannel))
                if (src.hasAttribute ("selectedAmp"))
                    dest.setAttribute ("selectedAmp", src.getStringAttribute ("selectedAmp"));

            if (spec.role == ModuleRole::cab && src.hasAttribute ("selectedCab"))
                dest.setAttribute ("selectedCab", src.getStringAttribute ("selectedCab"));

            if (spec.role == ModuleRole::amp)
                if (auto* dp = parametersOf (dest))
                    if (auto* sp = parametersOf (src))
                        for (auto attr : { "doublerActive", "doublerSpread" })
                            if (sp->hasAttribute (attr))
                                dp->setAttribute (attr, sp->getStringAttribute (attr));
            return;
        }

        auto* dc = findKid (*ds, spec.effectTag);
        auto* sc = findKid (*ss, spec.effectTag);
        if (dc != nullptr && sc != nullptr)
            copyDeep (*dc, *sc, { spec.effectTag + "Active" });
    }

    int signalRank (XmlElement& appModel, const ModuleSpec& spec)
    {
        // The state lists its sections in no signal order (Petrucci X: wahComp, preFX, EQ, cab, amp, volume, postFX),
        // so the role decides: pre-FX sections (in listed order) -> amp -> cab / EQ (linear, either order) -> post-FX.
        auto* params = parametersOf (appModel);
        if (params == nullptr)
            return -1;

        int preIndex = 0, postIndex = 0, result = -1;

        forEachKid (*params, [&] (XmlElement& s)
        {
            const auto role = classifySection (s.getTagName());
            if (! s.hasAttribute ("sectionActive") || ! role.has_value())
                return;

            int sectionRank = 0;
            switch (*role)
            {
                case ModuleRole::pre:  sectionRank = 100 + ++preIndex;  break;
                case ModuleRole::amp:  sectionRank = 200;               break;
                case ModuleRole::cab:
                case ModuleRole::eq:   sectionRank = 300;               break;
                case ModuleRole::post: sectionRank = 400 + ++postIndex; break;
            }

            if (s.getTagName() != spec.sectionTag)
                return;

            int child = 0;
            if (ModuleTypes::isPedal (spec.role) && ! spec.isWholeSection())
            {
                int i = 0;
                forEachKid (s, [&] (XmlElement& c) { ++i; if (c.getTagName() == spec.effectTag) child = i; });
                if (child == 0)
                    return;
            }

            result = sectionRank * 1000 + child;
        });

        return result;
    }

    bool isModuleOn (XmlElement& appModel, const ModuleSpec& spec)
    {
        auto* s = sectionOf (appModel, spec.sectionTag);
        if (s == nullptr)
            return false;

        if (ModuleTypes::isCore (spec.role) || spec.isWholeSection())
            return s->getStringAttribute ("sectionActive") == "true";

        auto* c = findKid (*s, spec.effectTag);
        return c != nullptr && c->getStringAttribute (spec.effectTag + "Active") == "true";
    }

    void setModuleOn (XmlElement& appModel, const ModuleSpec& spec, bool on)
    {
        auto* s = sectionOf (appModel, spec.sectionTag);
        if (s == nullptr)
            return;

        if (ModuleTypes::isCore (spec.role) || spec.isWholeSection())
        {
            setBool (*s, "sectionActive", on);
            return;
        }

        if (auto* c = findKid (*s, spec.effectTag))
            setBool (*c, spec.effectTag + "Active", on);
    }

    StringArray ampVariants (XmlElement& appModel)
    {
        StringArray tags;
        auto* params = parametersOf (appModel);
        if (params == nullptr)
            return tags;

        forEachKid (*params, [&] (XmlElement& s)
        {
            if (tags.isEmpty() && classifySection (s.getTagName()) == ModuleRole::amp)
                forEachKid (s, [&] (XmlElement& c) { tags.add (c.getTagName()); });
        });

        std::stable_sort (tags.begin(), tags.end(), [] (const String& a, const String& b)
                          { return ModuleTypes::ampVariantRank (a) < ModuleTypes::ampVariantRank (b); });
        return tags;
    }

    int selectedAmp (const XmlElement& appModel)
    {
        return appModel.getIntAttribute ("selectedAmp", 0);
    }

    String activeEqVariant (XmlElement& appModel, const String& eqSectionTag)
    {
        auto* s = sectionOf (appModel, eqSectionTag);
        if (s == nullptr)
            return {};

        StringArray eqs;
        forEachKid (*s, [&] (XmlElement& c) { eqs.add (c.getTagName()); });

        if (eqs.size() <= 1)
            return eqs[0];

        const auto amps = ampVariants (appModel);
        const auto amp = amps[selectedAmp (appModel)];
        const auto prefix = amp.endsWithIgnoreCase ("Amp") ? amp.dropLastCharacters (3) : amp;

        for (auto& e : eqs)
            if (prefix.isNotEmpty() && e.startsWithIgnoreCase (prefix))
                return e;

        return eqs[0];
    }

    int cabCount (XmlElement& appModel, const String& cabSectionTag)
    {
        auto* s = sectionOf (appModel, cabSectionTag);
        if (s == nullptr)
            return 1;

        int maxIndex = -1;
        for (int i = 0; i < s->getNumAttributes(); ++i)
        {
            const auto n = s->getAttributeName (i);
            if (n.startsWith ("leftCab") && n.endsWith ("MicType"))
            {
                const auto num = n.fromFirstOccurrenceOf ("leftCab", false, false).upToFirstOccurrenceOf ("MicType", false, false);
                if (num.containsOnly ("0123456789") && num.isNotEmpty())
                    maxIndex = jmax (maxIndex, num.getIntValue());
            }
        }

        return jmax (1, maxIndex + 1);
    }

    bool isBooleanValue (const String& v)
    {
        return v == "true" || v == "false";
    }

    String variantTitle (const String& variantTag)
    {
        auto t = variantTag;
        if (t.length() > 3 && t.endsWithIgnoreCase ("Amp"))
            t = t.dropLastCharacters (3);
        else if (t.length() > 2 && t.endsWith ("EQ"))
            t = t.dropLastCharacters (2);
        return ModuleTypes::humanise (t);
    }

    //==============================================================================
    namespace
    {
        template <typename Fn>
        void forEachTreeKid (const ValueTree& t, Fn&& fn)
        {
            auto sub = t.getChildWithName ("subModels");
            const auto& parent = sub.isValid() ? sub : t;
            for (int i = 0; i < parent.getNumChildren(); ++i)
                fn (parent.getChild (i));
        }

        ValueTree findTreeKid (const ValueTree& t, const String& tag)
        {
            ValueTree found;
            forEachTreeKid (t, [&] (const ValueTree& k) { if (! found.isValid() && k.hasType (Identifier (tag))) found = k; });
            return found;
        }

        void mergeInto (XmlElement& x, const ValueTree& t)
        {
            static const StringArray skip { "meters", "preset", "midiMap", "tunerParameters", "metronomeParameters" };

            for (int i = 0; i < t.getNumProperties(); ++i)
            {
                const auto name = t.getPropertyName (i);
                const auto& v = t.getProperty (name);
                x.setAttribute (name, v.isBool() ? String ((bool) v ? "true" : "false") : v.toString());
            }

            forEachTreeKid (t, [&] (const ValueTree& k)
            {
                const auto tag = k.getType().toString();
                if (skip.contains (tag))
                    return;
                if (auto* xk = findKid (x, tag))
                    mergeInto (*xk, k);
            });
        }
    }

    std::optional<PresetFile> readPresetFile (const File& f)
    {
        MemoryBlock data;
        if (! f.loadFileAsData (data) || data.getSize() < 8)
            return std::nullopt;

        auto root = ValueTree::readFromData (data.getData(), data.getSize());
        if (! root.isValid())
            return std::nullopt;

        auto app = root.hasType ("appModel") ? root : root.getChildWithName ("appModel");
        if (! app.isValid() || ! findTreeKid (app, "parameters").isValid())
            return std::nullopt;

        PresetFile p;
        p.name = root.getProperty ("name", f.getFileNameWithoutExtension()).toString();
        p.appModel = app;
        return p;
    }

    void applyPreset (XmlElement& appModel, const ValueTree& presetApp)
    {
        // appModel attributes: only the selections (not the preset ids / version)
        for (auto attr : { "selectedAmp", "selectedCab", "selectedMode" })
            if (presetApp.hasProperty (attr))
                appModel.setAttribute (attr, presetApp.getProperty (attr).toString());

        if (auto* params = parametersOf (appModel))
        {
            auto p = findTreeKid (presetApp, "parameters");
            if (p.isValid())
                mergeInto (*params, p);
        }
    }

    bool isActiveInPreset (const ValueTree& presetApp, const String& sectionTag, const String& effectTag)
    {
        auto section = findTreeKid (findTreeKid (presetApp, "parameters"), sectionTag);
        if (! section.isValid() || ! (bool) section.getProperty ("sectionActive", true))
            return false;

        if (effectTag.isEmpty())
            return true;

        auto fx = findTreeKid (section, effectTag);
        return fx.isValid() && (bool) fx.getProperty (Identifier (effectTag + "Active"), false);
    }

    int presetSelectedAmp (const ValueTree& presetApp)
    {
        return (int) presetApp.getProperty ("selectedAmp", 0);
    }

    var presetGlobal (const ValueTree& presetApp, const Identifier& name, const var& fallback)
    {
        return findTreeKid (presetApp, "parameters").getProperty (name, fallback);
    }
}
