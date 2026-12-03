#pragma once
#include "Common.h"
#include "Modules/ModuleTypes.h"

/** The controls of one module, derived from the plugin's state model. */
namespace ModuleControls
{
    struct Control
    {
        String childTag;      // pedal / amp variant / EQ variant node; empty = attribute of the section (cab);
                              // globalTag = the plugin's global "parameters" node (doubler)
        String attr;          // state attribute, e.g. "overdriveDrive"
        String label;         // "Drive"
        bool isToggle = false;
        int priority = 1000;  // panel order: lower = further left / more important
    };

    /** childTag of controls in the plugin's global parameters node. */
    inline const String globalTag { "@params" };

    /** The state node a control lives in. */
    XmlElement* nodeOf (XmlElement& appModel, const ModuleSpec&, const String& childTag);

    /** All controls of the module, in panel order. Uses the selected amp / EQ variant. */
    std::vector<Control> list (XmlElement& appModel, const ModuleSpec&);

    /** The controls worth putting on the module's face (knobs first, then toggles), in panel order.
        Leaves out the fiddly ones (tempo sync, note values, pan, phase, IR paths, room mics ...). */
    std::vector<Control> forFace (const std::vector<Control>&, ModuleRole, int maxKnobs, int maxToggles);

    /** EQ band gains sorted by band number - drawn as faders on the EQ face. */
    std::vector<Control> eqBands (const std::vector<Control>&);
}
