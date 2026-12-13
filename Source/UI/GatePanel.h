#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/KnobComponent.h"
#include "UI/Widgets.h"

/** GATE and TRANSPOSE (moved out of the header): two big knobs with - / + steppers, and under each a switch to keep
    it the same in every preset (else each preset has its own). Content of a drawer. */
class GateTransposePanel final : public Component,
                                 private Timer
{
public:
    explicit GateTransposePanel (ChainEngine&);
    ~GateTransposePanel() override;

    /** Re-reads both from the engine (a preset was loaded, the drawer opened). */
    void refresh();

    void resized() override;
    void paint (Graphics&) override;

private:
    void timerCallback() override;
    void nudgeGate (double db);
    void nudgeTranspose (int semitones);

    ChainEngine& engine;
    std::unique_ptr<KnobComponent> gateKnob, transposeKnob;
    BarButton gateOnButton { "GATE ON", true }, gateDown { "-" }, gateUp { "+" };
    BarButton transposeDown { "-" }, transposeUp { "+" }, transposeReset { "RESET TO 0" };
    BarButton gateGlobalButton { "SAME IN EVERY PRESET", true }, transposeGlobalButton { "SAME IN EVERY PRESET", true };
    Rectangle<int> gateColumn, transposeColumn;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GateTransposePanel)
};
