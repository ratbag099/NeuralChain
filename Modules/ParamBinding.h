#pragma once
#include "Common.h"

/** Finds the host (VST3) parameter that corresponds to an attribute of the plugin's internal state.

    JUCE-built VST3 plugins publish each parameter under VST3 ID = hashCode(parameterID) (top bit cleared), so if
    the plugin's parameter IDs equal its state attribute names ("overdriveDrive") the match is exact. Second try:
    the display name with spaces/case removed ("Overdrive Drive" -> "overdrivedrive"). Attributes that match
    neither are changed through the plugin state instead (slower, applied when a knob is released). */
class ParamBinding
{
public:
    explicit ParamBinding (AudioPluginInstance&);

    AudioProcessorParameter* find (const String& attribute) const;

    /** For diagnostics: how attributes were matched. */
    struct Stats { int byId = 0, byName = 0, unbound = 0; };
    Stats statsFor (const StringArray& attributes) const;

    static String normalise (const String&);

private:
    std::map<uint32, AudioProcessorParameter*> byId;
    std::map<String, AudioProcessorParameter*> byName;
};
