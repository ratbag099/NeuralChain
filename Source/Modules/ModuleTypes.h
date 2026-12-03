#pragma once
#include "Common.h"

/** Where a module sits in the chain:  PRE pedals -> AMP -> CAB -> EQ -> POST pedals. */
enum class ModuleRole { pre, amp, cab, eq, post };

namespace ModuleTypes
{
    String roleName (ModuleRole);                         // "pre", "amp", ... (stable, used in files)
    std::optional<ModuleRole> roleFromName (const String&);
    String roleTitle (ModuleRole);                        // "Pre FX", "Amp", ...
    inline bool isCore (ModuleRole r)                     { return r == ModuleRole::amp || r == ModuleRole::cab || r == ModuleRole::eq; }
    inline bool isPedal (ModuleRole r)                    { return r == ModuleRole::pre || r == ModuleRole::post; }

    /** Effect node tag -> canonical type used for the "one of each type" rule.
        "overdrive1" -> "drive", "drive" -> "drive", "preDelay" -> "delay", "autoWah" -> "wah", "chorus2" -> "chorus" */
    String canonicalEffectType (const String& effectTag);
    String effectTypeTitle (const String& type);          // "drive" -> "Drive"

    /** camelCase -> words: "preDelay" -> "Pre Delay", "overdrive1" -> "Overdrive 1", "leftCabMicLevel" -> "Left Cab Mic Level" */
    String humanise (const String& camel);

    /** Enclosure colour of a pedal of that type. */
    Colour effectColour (const String& type);

    /** "Archetype Petrucci X" -> "Petrucci X", "Darkglass Ultimate" -> "Darkglass Ultimate" */
    String shortPluginName (const String& pluginName);

    /** Rank used to order amp variants the way Neural DSP numbers them (piezo, clean, crunch, rhythm, lead).
        Verified against the factory presets of Petrucci X, Nolly X and Plini X. */
    int ampVariantRank (const String& variantTag);
}

/** One module = one section (or one pedal) of one plugin. Each module runs in its own plugin instance
    in which every other section is switched off. */
struct ModuleSpec
{
    PluginDescription plugin;
    ModuleRole role = ModuleRole::pre;
    String sectionTag;     // e.g. "preFXParameters", "ampParameters"
    String effectTag;      // pedal node, e.g. "overdrive" (empty for amp / cab / eq, and for a whole-section pedal)
    String effectType;     // canonical type, e.g. "drive" (empty for amp / cab / eq)
    String label;          // built-in blocks: the capture / IR name shown instead of the module title

    /** Built-in blocks (NAM capture, IR cab) run in NeuralChain itself, not in a plugin. */
    bool isNative() const                    { return plugin.pluginFormatName == "NeuralChain"; }
    /** A built-in block that plays a file (NAM capture, IR) - it has a file browser instead of a plugin window. */
    bool isNativeFile() const                { return isNative() && (plugin.fileOrIdentifier == "native:nam" || plugin.fileOrIdentifier == "native:ir"); }

    /** A pedal that is a whole section of its own (Petrucci X volume pedal, an octaver / pitch section such as in
        Gojira X): switched with the section, no pedal node inside it. */
    bool isWholeSection() const              { return ModuleTypes::isPedal (role) && effectTag.isEmpty() && ! isNative(); }

    bool isValid() const                     { return plugin.fileOrIdentifier.isNotEmpty() && sectionTag.isNotEmpty(); }
    String title() const;                    // "Overdrive", "Amp", "Cab", "EQ"
    String sourceName() const                { return ModuleTypes::shortPluginName (plugin.name); }
    bool sameSource (const ModuleSpec& o) const;

    std::unique_ptr<XmlElement> createXml() const;
    static std::optional<ModuleSpec> fromXml (const XmlElement&);
};
