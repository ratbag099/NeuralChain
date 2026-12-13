#pragma once
#include "Common.h"
#include "Modules/ModuleTypes.h"

/** Reads and edits the internal state of Neural DSP "X"-generation plugins (Petrucci X, Nolly X, Plini X,
    Darkglass Ultimate ...).

    A hosted VST3's state (getStateInformation) is JUCE binary XML <VST3PluginState>; its <IComponent> holds the
    plugin's own chunk, which for these plugins is again JUCE binary XML - an <appModel> tree:

        appModel @selectedAmp @selectedCab
          subModels/parameters @gateActive @gateThreshold @transpose @doublerActive @inputGain @outputGain
            subModels/preFXParameters @sectionActive        (also: pedalParameters, wahCompParameters)
              subModels/overdrive @overdriveActive @overdriveDrive @overdriveTone ...
            subModels/ampParameters @sectionActive          (also: preampParameters)
              subModels/cleanAmp @cleanGain ...              (variant chosen by appModel@selectedAmp)
            subModels/cabParameters @sectionActive @leftCabPosition ...
            subModels/eqParameters @sectionActive
              subModels/cleanEQ @cleanEQBand1 ...            (one per amp variant, or a single "EQ")
            subModels/postFXParameters @sectionActive       (also: fxParameters)

    (Layout taken from the user's own presets and saved states.) Plugins with other formats are "unsupported":
    they can still be listed, but cannot be split into modules. */
namespace NdspModel
{
    struct DecodedState
    {
        std::unique_ptr<XmlElement> outer;   // <VST3PluginState>
        MemoryBlock component;               // original IComponent bytes
        int innerSize = 0;                   // length of the XML text inside 'component'
        std::unique_ptr<XmlElement> model;   // <appModel>, editable
    };

    std::optional<DecodedState> decode (const MemoryBlock& pluginState);
    MemoryBlock encode (const DecodedState&);

    //==============================================================================
    struct Child
    {
        String tag;            // "overdrive", "cleanAmp", "cleanEQ"
        String type;           // effects: canonical type ("drive"); amps / EQs: empty
        StringArray attrs;     // attribute names, without the on/off switch
        String activeAttr;     // "overdriveActive" (empty if none)
    };

    struct Section
    {
        String tag;                              // "preFXParameters"
        std::optional<ModuleRole> role;          // nullopt = utility (tuner, metronome, MIDI ...)
        std::vector<Child> children;             // pedals, amp variants or EQ variants
        StringArray attrs;                       // the section's own attributes except sectionActive (cab controls)
        bool whole = false;                      // a pedal that is the whole section (volume, octaver, pitch section)
        String type;                             // its canonical effect type ("volume", "octaver", "pitch")
    };

    struct Info
    {
        bool supported = false;
        std::vector<Section> sections;

        const Section* findSection (const String& tag) const;
    };

    Info analyse (const XmlElement& appModel);
    std::optional<ModuleRole> classifySection (const String& tag);

    //==============================================================================
    XmlElement* parametersOf (XmlElement& appModel);
    XmlElement* sectionOf (XmlElement& appModel, const String& sectionTag);
    XmlElement* childOf (XmlElement& appModel, const String& sectionTag, const String& childTag);
    /** The nodes inside a section (inside its <subModels>). */
    std::vector<XmlElement*> kidsOf (XmlElement& section);

    /** Switches everything off except the module (which is set on/off), disables the plugin's own gate (NeuralChain
        has one global gate) and sets transpose. The plugin's doubler is kept on amp modules (it is the amp block's
        "Doubler" switch) and switched off everywhere else. Returns false if the module was not found. */
    bool isolate (XmlElement& appModel, const ModuleSpec&, bool moduleOn, int transposeSemitones);

    /** Shared instance: several modules of one plugin running in ONE instance (neighbouring blocks). Every section
        and pedal that no member uses is switched off; each member's section / pedal is set to its own on/off. The
        doubler stays only if the group has the amp. */
    struct Member { ModuleSpec spec; bool on = true; };
    bool isolateGroup (XmlElement& appModel, const std::vector<Member>&, int transposeSemitones);

    /** True if a section or pedal that no member uses is switched on - e.g. a fresh instance loaded its own default
        preset after it was isolated, so a new reverb block would play the plugin's whole chain. */
    bool othersActive (const XmlElement& appModel, const std::vector<Member>&);

    /** Copies one module's values (its section, or its pedal node, with everything below) from another state of the
        same plugin. Amp: also the amp channel and the doubler; cab: the cab model; EQ: the channel only if
        'eqTakesChannel' (no amp in the group). */
    void copyModule (XmlElement& destAppModel, XmlElement& srcAppModel, const ModuleSpec&, bool eqTakesChannel);

    /** Position of a module in the plugin's own signal chain: pre-FX sections -> amp -> cab / EQ -> post-FX, pedals in
        their section's order. Cab and EQ are linear filters, so their order does not matter: they share a rank.
        -1 if the module is not in this state. */
    int signalRank (XmlElement& appModel, const ModuleSpec&);

    bool isModuleOn (XmlElement& appModel, const ModuleSpec&);
    void setModuleOn (XmlElement& appModel, const ModuleSpec&, bool on);

    /** Amp variants in the plugin's own numbering (appModel@selectedAmp indexes this list). */
    StringArray ampVariants (XmlElement& appModel);
    int selectedAmp (const XmlElement& appModel);
    /** The EQ variant that belongs to the selected amp ("cleanEQ" for "cleanAmp"), or the only one. */
    String activeEqVariant (XmlElement& appModel, const String& eqSectionTag);

    /** Number of cab models (from leftCab<N>MicType attributes), 1 if the plugin has a single cab. */
    int cabCount (XmlElement& appModel, const String& cabSectionTag);

    bool isBooleanValue (const String& v);

    //==============================================================================
    // Neural DSP preset files (C:\ProgramData\Neural DSP\<plugin>\...\<name>.xml): a JUCE ValueTree in binary form,
    //     <plugin-id> @version @name  /  appModel @selectedAmp  /  subModels / parameters ... (same layout as the state)

    struct PresetFile
    {
        String name;
        ValueTree appModel;
    };

    std::optional<PresetFile> readPresetFile (const File&);

    /** Copies every value of a preset's appModel into a state model (matching nodes by tag). Booleans are written
        as "true" / "false" like the plugin's own state. Leaves out meters, MIDI maps and the preset info. */
    void applyPreset (XmlElement& appModel, const ValueTree& presetAppModel);

    /** Section / pedal of a preset that is switched on ("sectionActive" and the pedal's "<tag>Active"). */
    bool isActiveInPreset (const ValueTree& presetAppModel, const String& sectionTag, const String& effectTag);
    /** The preset's amp channel (appModel@selectedAmp). */
    int presetSelectedAmp (const ValueTree& presetAppModel);
    /** A value of the preset's global "parameters" node (gateActive, gateThreshold, transpose, inputGain ...). */
    var presetGlobal (const ValueTree& presetAppModel, const Identifier& name, const var& fallback);
    /** "cleanAmp" -> "Clean", "leadEQ" -> "Lead", "EQ" -> "EQ" */
    String variantTitle (const String& variantTag);
}
