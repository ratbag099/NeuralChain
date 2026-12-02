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
        std::optional<ModuleRole> role;          // nullopt = utility (tuner, metronome, volume ...)
        std::vector<Child> children;             // pedals, amp variants or EQ variants
        StringArray attrs;                       // the section's own attributes except sectionActive (cab controls)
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

    /** Switches everything off except the module (which is set on/off), disables the plugin's own gate and doubler
        (NeuralChain has one global gate) and sets transpose. Returns false if the module was not found. */
    bool isolate (XmlElement& appModel, const ModuleSpec&, bool moduleOn, int transposeSemitones);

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
    /** "cleanAmp" -> "Clean", "leadEQ" -> "Lead", "EQ" -> "EQ" */
    String variantTitle (const String& variantTag);
}
