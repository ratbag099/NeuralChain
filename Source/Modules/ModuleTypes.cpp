#include "Modules/ModuleTypes.h"

namespace ModuleTypes
{
    String roleName (ModuleRole r)
    {
        switch (r)
        {
            case ModuleRole::pre:  return "pre";
            case ModuleRole::amp:  return "amp";
            case ModuleRole::cab:  return "cab";
            case ModuleRole::eq:   return "eq";
            case ModuleRole::post: return "post";
        }
        return "pre";
    }

    std::optional<ModuleRole> roleFromName (const String& s)
    {
        for (auto r : { ModuleRole::pre, ModuleRole::amp, ModuleRole::cab, ModuleRole::eq, ModuleRole::post })
            if (roleName (r) == s)
                return r;
        return std::nullopt;
    }

    String roleTitle (ModuleRole r)
    {
        switch (r)
        {
            case ModuleRole::pre:  return "Pre FX";
            case ModuleRole::amp:  return "Amp";
            case ModuleRole::cab:  return "Cab";
            case ModuleRole::eq:   return "EQ";
            case ModuleRole::post: return "Post FX";
        }
        return {};
    }

    String canonicalEffectType (const String& effectTag)
    {
        auto t = effectTag.toLowerCase().trim();

        while (t.isNotEmpty() && CharacterFunctions::isDigit (t.getLastCharacter()))
            t = t.dropLastCharacters (1);

        // "preDelay" / "postDelay" are delays placed before / after the amp
        for (auto prefix : { "pre", "post" })
            if (t.startsWith (prefix) && t.length() > String (prefix).length() + 2)
                t = t.substring (String (prefix).length());

        if (t == "overdrive" || t == "od" || t == "drive" || t.contains ("screamer"))   return "drive";
        if (t.contains ("wah"))                                                          return "wah";
        if (t.startsWith ("comp"))                                                       return "compressor";
        if (t.contains ("octav"))                                                        return "octaver";
        if (t.startsWith ("dist"))                                                       return "distortion";
        if (t.startsWith ("trem"))                                                       return "tremolo";
        if (t.contains ("verb"))                                                         return "reverb";
        if (t.contains ("delay") || t.contains ("echo"))                                 return "delay";
        if (t.contains ("whammy") || t.contains ("pitch") || t.contains ("harmon"))      return "pitch";
        return t;
    }

    String effectTypeTitle (const String& type)
    {
        if (type.isEmpty())
            return {};
        if (type == "eq")
            return "EQ";
        return type.substring (0, 1).toUpperCase() + type.substring (1);
    }

    String humanise (const String& camel)
    {
        String out;
        juce_wchar prev = 0;

        for (auto c : camel)
        {
            const bool boundary = out.isNotEmpty()
                && ((CharacterFunctions::isUpperCase (c) && ! CharacterFunctions::isUpperCase (prev))
                    || (CharacterFunctions::isDigit (c) && ! CharacterFunctions::isDigit (prev))
                    || (! CharacterFunctions::isDigit (c) && CharacterFunctions::isDigit (prev)));

            if (boundary)
                out << ' ';

            out << (out.isEmpty() ? CharacterFunctions::toUpperCase (c) : c);
            prev = c;
        }

        // keep acronyms readable
        return out.replace ("E Q", "EQ").replace ("Eq ", "EQ ").replace ("Hpf", "HPF").replace ("Lpf", "LPF")
                  .replace ("I R", "IR").replace ("Ir ", "IR ");
    }

    Colour effectColour (const String& type)
    {
        // flat palette shared by the grid tiles, gear faces and footswitches
        if (type == "amp")         return Colour (0xfff2a65a);
        if (type == "cab")         return Colour (0xffe9c46a);
        if (type == "eq")          return Colour (0xff9fb1c9);
        if (type == "drive")       return Colour (0xff45c27a);
        if (type == "distortion")  return Colour (0xffe8833a);
        if (type == "fuzz")        return Colour (0xffe05a4f);
        if (type == "boost")       return Colour (0xffd9c34a);
        if (type == "compressor")  return Colour (0xff5b8def);
        if (type == "wah")         return Colour (0xffa77be8);
        if (type == "octaver")     return Colour (0xffd96bb5);
        if (type == "pitch")       return Colour (0xffe07bb0);
        if (type == "chorus")      return Colour (0xff5fd0e6);
        if (type == "flanger")     return Colour (0xffb07ad9);
        if (type == "phaser")      return Colour (0xffef8f5a);
        if (type == "tremolo")     return Colour (0xffd2b05a);
        if (type == "delay")       return Colour (0xff2ec4b6);
        if (type == "reverb")      return Colour (0xff7a90b8);
        if (type == "volume")      return Colour (0xff9aa3b0);
        if (type == "utility")     return Colour (0xff7fb8a4);
        return Colour (0xff8f96a3);
    }

    String shortPluginName (const String& pluginName)
    {
        // "Archetype Plini X" / "Archetype: Plini X" -> "Plini X"
        auto n = pluginName.trim();
        if (n.startsWithIgnoreCase ("Archetype") && n.length() > 9 && (n[9] == ' ' || n[9] == ':'))
            n = n.substring (9).trimCharactersAtStart (": ");
        return n.isNotEmpty() ? n : pluginName.trim();
    }

    int ampVariantRank (const String& variantTag)
    {
        const auto t = variantTag.toLowerCase();
        if (t.contains ("piezo"))   return 0;
        if (t.contains ("clean"))   return 1;
        if (t.contains ("crunch"))  return 2;
        if (t.contains ("rhythm"))  return 3;
        if (t.contains ("lead"))    return 4;
        return 5;
    }
}

//==============================================================================
String ModuleSpec::title() const
{
    if (label.isNotEmpty())
        return label;

    if (isWholeSection())
        return ModuleTypes::humanise (sectionTag.upToLastOccurrenceOf ("Parameters", false, false));

    if (ModuleTypes::isPedal (role))
        return ModuleTypes::humanise (effectTag);

    return ModuleTypes::roleTitle (role);
}

bool ModuleSpec::sameSource (const ModuleSpec& o) const
{
    return plugin.fileOrIdentifier == o.plugin.fileOrIdentifier && plugin.uniqueId == o.plugin.uniqueId
        && role == o.role && sectionTag == o.sectionTag && effectTag == o.effectTag;
}

std::unique_ptr<XmlElement> ModuleSpec::createXml() const
{
    auto xml = std::make_unique<XmlElement> ("Module");
    xml->setAttribute ("role", ModuleTypes::roleName (role));
    xml->setAttribute ("section", sectionTag);
    xml->setAttribute ("effect", effectTag);
    xml->setAttribute ("type", effectType);
    if (label.isNotEmpty())
        xml->setAttribute ("label", label);

    if (auto d = plugin.createXml())
        xml->addChildElement (d.release());

    return xml;
}

std::optional<ModuleSpec> ModuleSpec::fromXml (const XmlElement& e)
{
    ModuleSpec s;
    auto role = ModuleTypes::roleFromName (e.getStringAttribute ("role"));
    auto* d = e.getChildByName ("PLUGIN");

    if (! role || d == nullptr || ! s.plugin.loadFromXml (*d))
        return std::nullopt;

    s.role = *role;
    s.sectionTag = e.getStringAttribute ("section");
    s.effectTag = e.getStringAttribute ("effect");
    s.effectType = e.getStringAttribute ("type");
    s.label = e.getStringAttribute ("label");
    return s;
}
