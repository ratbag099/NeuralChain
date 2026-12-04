#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Control/FootController.h"

/** Big-text view for playing live, readable from the floor:

        CPU ====                 BANK 03 · PRESET B                 OUT ====
                              Petrucci Lead                (huge)
                              ( o SCENE A )            o o o o   (metronome: the beat it is on)
                                                         120 BPM
           [comp] - [drive] - [amp] - [cab] - [eq] - [delay] ...   (switched-off blocks dimmed)
                             \- [amp B] - [cab B] -/               (parallel lane)
        [ 1 SCENE A ][ 2 SCENE B ][ 3 ... ][ 4 ... ][ 5 ... ][ 6 MODE ]   (what the footswitches do now)
                               TAP ANYWHERE TO CLOSE

    Footswitches keep working while it is open. Tap to close, swipe left / right for the next / previous preset. */
class StageView final : public Component,
                        private Timer
{
public:
    StageView (ChainEngine&, FootController&);

    std::function<String()> getLocation, getName;
    std::function<float()> getCpu, getLevel;          // 0 .. 1 load, linear peak
    std::function<int()> getPath;
    std::function<void()> onClose, onPrevPreset, onNextPreset;

    void visibilityChanged() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void timerCallback() override;
    String signature() const;
    void paintChain (Graphics&, Rectangle<float> area);
    void paintSwitches (Graphics&, Rectangle<float> area);
    void paintMetronome (Graphics&, Rectangle<float> area);
    String metronomeState() const;

    ChainEngine& engine;
    FootController& foot;
    String lastSignature, lastMetronome;
    float shownLevel = 0.0f, shownCpu = 0.0f;
    const Rectangle<int> metronomeArea { 830, 200, 350, 84 };   // right of the scene pill
};
