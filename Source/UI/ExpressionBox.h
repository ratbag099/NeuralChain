#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/KnobComponent.h"
#include "UI/Widgets.h"

/** Setup of one expression pedal mapping (MIDI panel: tap a "CC > knob" line). Shows the pedal live (the raw CC and
    where that puts the knob), sets heel / toe from where the pedal really stops, the knob range it sweeps and the
    curve. REMOVE deletes the mapping. */
class ExpressionBox final : public Component,
                            private Timer
{
public:
    ExpressionBox (ChainEngine&, int mapIndex);

    void resized() override;
    void paint (Graphics&) override;

private:
    void timerCallback() override;
    bool valid() const;
    ChainEngine::ExprMap current() const;
    void apply (const std::function<void (ChainEngine::ExprMap&)>& change);
    void close();

    ChainEngine& engine;
    const int index;
    const int cc;
    int shownValue = -2;

    BarButton heelButton { "SET HEEL" }, toeButton { "SET TOE" }, resetButton { "FULL 0-127" };
    SegmentedControl curve { { "LINEAR", "SLOW START", "FAST START" } };
    std::unique_ptr<KnobComponent> loKnob, hiKnob;
    BarButton removeButton { "REMOVE MAPPING", false, Theme::danger };
    Rectangle<int> titleArea, meterArea, calibArea, curveLabel, rangeLabel;
};
