#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/KnobComponent.h"

/** A KnobComponent wired to one control of a block: values go through the engine (so scenes record them),
    long-press offers MIDI learn for an expression pedal. */
inline std::unique_ptr<KnobComponent> makeControlKnob (ChainEngine& engine, SlotProcessor* slot,
                                                       const ModuleControls::Control& control, KnobComponent::Config cfg)
{
    const auto initial = slot->getControlValue (control);
    cfg.name = control.label;
    cfg.isToggle = control.isToggle;
    cfg.min = 0.0;
    cfg.max = 1.0;
    cfg.defaultValue = initial.normalised;

    auto* e = &engine;
    cfg.get = [slot, control] { return (double) slot->getControlValue (control).normalised; };
    cfg.set = [e, slot, control] (double v) { e->setControl (slot, control, (float) v, false); };
    cfg.commit = [e, slot, control] (double v) { e->setControl (slot, control, (float) v, true); };
    cfg.textFor = [slot, control] (double v) { return slot->getControlText (control, (float) v); };
    cfg.begin = [slot, control] { slot->beginGesture (control); };
    cfg.end = [slot, control] { slot->endGesture (control); };
    if (! control.isToggle)
        cfg.onLearn = [e, slot, control] { e->startMidiLearn (slot, SlotProcessor::keyOf (control)); };

    auto knob = std::make_unique<KnobComponent> (cfg);
    knob->setEnabled (initial.editable);
    return knob;
}
