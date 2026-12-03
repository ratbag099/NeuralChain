#include "Modules/ModuleControls.h"
#include "Modules/NdspModel.h"

namespace ModuleControls
{
    namespace
    {
        // Panel order, left to right (amp heads and pedals share it)
        const char* const panelOrder[] = {
            "gain", "drive", "distortion", "fuzz", "compression", "comp", "threshold", "thres", "sensitivity",
            "attack", "decay", "range", "position", "distance", "miclevel", "up", "down", "direct", "tone",
            "bass", "lowmid", "mid", "highmid", "treble", "presence", "resonance", "depth", "tight", "body",
            "time", "feedback", "rate", "space", "shimmer", "mix", "blend", "master", "level", "volume", "output" };

        const char* const notOnFace[] = {
            "tempo", "note", "sync", "unlinked", "path", "custom", "phase", "pan", "stereo", "crossfeed",
            "link", "freq", "type", "lowcut", "highcut", "predelay", "modulation", "crystals", "tape", "spread" };

        int priorityOf (const String& label)
        {
            const auto l = label.toLowerCase().removeCharacters (" ");
            for (int i = 0; i < (int) std::size (panelOrder); ++i)
                if (l.contains (panelOrder[i]))
                    return i;
            return 100;
        }

        bool allowedOnFace (const Control& c, ModuleRole role)
        {
            const auto l = c.label.toLowerCase().removeCharacters (" ");

            if (role == ModuleRole::cab)
                return ! c.isToggle && ! l.contains ("room")
                    && (l.contains ("position") || l.contains ("distance") || l.contains ("miclevel"));

            if (role == ModuleRole::eq)
                return l == "hpf" || l == "lpf";

            for (auto w : notOnFace)
                if (l.contains (w))
                    return false;

            return true;
        }

        String stripPrefix (const String& attr, const String& childTag)
        {
            for (auto prefix : { childTag, childTag.endsWithIgnoreCase ("Amp") ? childTag.dropLastCharacters (3) : String(),
                                 childTag.endsWith ("EQ") ? childTag.dropLastCharacters (2) : String() })
                if (prefix.isNotEmpty() && attr.startsWithIgnoreCase (prefix) && attr.length() > prefix.length())
                    return attr.substring (prefix.length());

            return attr;
        }

        String cabLabel (const String& attr)
        {
            for (auto [from, to] : { std::pair<const char*, const char*> { "leftRoom", "L Room " }, { "rightRoom", "R Room " },
                                     { "leftCab", "L " }, { "rightCab", "R " }, { "left", "L " }, { "right", "R " } })
                if (attr.startsWith (from))
                    return String (to) + ModuleTypes::humanise (attr.substring ((int) strlen (from)));

            return ModuleTypes::humanise (attr);
        }

        bool isUsableValue (const String& v)
        {
            return NdspModel::isBooleanValue (v) || (v.isNotEmpty() && v.containsOnly ("-+.0123456789eE"));
        }

        void addAttributes (std::vector<Control>& out, const XmlElement& node, const String& childTag,
                            const String& skipAttr, bool isCab)
        {
            for (int i = 0; i < node.getNumAttributes(); ++i)
            {
                const auto attr = node.getAttributeName (i);
                const auto value = node.getAttributeValue (i);

                if (attr == skipAttr || attr == "sectionActive" || ! isUsableValue (value))
                    continue;

                Control c;
                c.childTag = childTag;
                c.attr = attr;
                c.label = isCab ? cabLabel (attr) : ModuleTypes::humanise (stripPrefix (attr, childTag));
                c.isToggle = NdspModel::isBooleanValue (value);
                c.priority = priorityOf (c.label);
                out.push_back (c);
            }
        }

        int bandNumber (const String& label)
        {
            return label.fromFirstOccurrenceOf ("Band", false, true).trim().getIntValue();
        }
    }

    std::vector<Control> list (XmlElement& appModel, const ModuleSpec& spec)
    {
        std::vector<Control> out;
        auto* section = NdspModel::sectionOf (appModel, spec.sectionTag);
        if (section == nullptr)
            return out;

        switch (spec.role)
        {
            case ModuleRole::pre:
            case ModuleRole::post:
                if (spec.isWholeSection())
                {
                    // the section's own knobs and those of the nodes inside it (Petrucci X: <volume volumeGain ...>)
                    addAttributes (out, *section, {}, "sectionActive", false);
                    for (auto* kid : NdspModel::kidsOf (*section))
                        addAttributes (out, *kid, kid->getTagName(), {}, false);
                }
                else if (auto* fx = NdspModel::childOf (appModel, spec.sectionTag, spec.effectTag))
                    addAttributes (out, *fx, spec.effectTag, spec.effectTag + "Active", false);
                break;

            case ModuleRole::amp:
            {
                const auto variants = NdspModel::ampVariants (appModel);
                auto variant = variants[NdspModel::selectedAmp (appModel)];
                if (variant.isEmpty())
                    variant = variants[0];

                if (auto* amp = NdspModel::childOf (appModel, spec.sectionTag, variant))
                    addAttributes (out, *amp, variant, {}, false);

                // the plugin's doubler lives in its global parameters; NeuralChain keeps it on the amp block
                if (auto* params = NdspModel::parametersOf (appModel))
                {
                    if (params->hasAttribute ("doublerActive"))
                        out.push_back ({ globalTag, "doublerActive", "Doubler", true, 900 });
                    if (params->hasAttribute ("doublerSpread"))
                        out.push_back ({ globalTag, "doublerSpread", "Doubler Spread", false, 900 });
                }
                break;
            }

            case ModuleRole::eq:
            {
                const auto variant = NdspModel::activeEqVariant (appModel, spec.sectionTag);
                if (auto* eq = NdspModel::childOf (appModel, spec.sectionTag, variant))
                    addAttributes (out, *eq, variant, variant + "Active", false);
                break;
            }

            case ModuleRole::cab:
                addAttributes (out, *section, {}, {}, true);
                break;
        }

        // attribute order in the plugin state is arbitrary: use panel order, then alphabetical
        std::stable_sort (out.begin(), out.end(), [] (const Control& a, const Control& b)
        {
            if (a.isToggle != b.isToggle)  return ! a.isToggle;
            if (a.priority != b.priority)  return a.priority < b.priority;
            return a.label.compareNatural (b.label) < 0;
        });

        return out;
    }

    XmlElement* nodeOf (XmlElement& appModel, const ModuleSpec& spec, const String& childTag)
    {
        if (childTag == globalTag)   return NdspModel::parametersOf (appModel);
        if (childTag.isEmpty())      return NdspModel::sectionOf (appModel, spec.sectionTag);
        return NdspModel::childOf (appModel, spec.sectionTag, childTag);
    }

    std::vector<Control> forFace (const std::vector<Control>& all, ModuleRole role, int maxKnobs, int maxToggles)
    {
        std::vector<Control> knobs, toggles;

        for (auto& c : all)
        {
            if (! allowedOnFace (c, role))
                continue;

            if (c.isToggle && (int) toggles.size() < maxToggles)
                toggles.push_back (c);
            else if (! c.isToggle && (int) knobs.size() < maxKnobs)
                knobs.push_back (c);
        }

        if (role == ModuleRole::cab)   // L controls first, then R
            std::stable_sort (knobs.begin(), knobs.end(), [] (const Control& a, const Control& b)
                              { return a.label.startsWith ("L") && b.label.startsWith ("R"); });

        knobs.insert (knobs.end(), toggles.begin(), toggles.end());
        return knobs;
    }

    std::vector<Control> eqBands (const std::vector<Control>& all)
    {
        std::vector<Control> bands;

        for (auto& c : all)
        {
            const auto l = c.label.toLowerCase();
            if (! c.isToggle && l.contains ("band") && ! l.contains ("freq") && ! l.contains (" q"))
                bands.push_back (c);
        }

        std::stable_sort (bands.begin(), bands.end(), [] (const Control& a, const Control& b)
                          { return bandNumber (a.label) < bandNumber (b.label); });
        return bands;
    }
}
