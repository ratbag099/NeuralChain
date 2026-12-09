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

    Footswitches keep working while it is open. Tap to close, swipe left / right for the next / previous preset.

    Layout: drawn on a fixed design surface, scaled uniformly and centred. In full screen that surface is 1280 x 800
    (16:10, the Steam Deck's screen) and the ratio is locked - a screen of another shape gets bars around it, never a
    stretched or rearranged view. In a window it is the app's own 1200 x 800. */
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
    void resized() override                         { repaint(); }
    void mouseUp (const MouseEvent&) override;

    static constexpr float designHeight = 800.0f;
    static constexpr float fullScreenWidth = 1280.0f, windowWidth = 1200.0f;   // 16:10 locked in full screen

    /** Width of the design surface now (1280 in full screen, 1200 in a window). */
    float designWidth() const;
    /** Design surface -> this component (uniform scale, centred). */
    AffineTransform designTransform() const;

private:
    void timerCallback() override;
    String signature() const;
    void paintChain (Graphics&, Rectangle<float> area);
    void paintSwitches (Graphics&, Rectangle<float> area);
    void paintMetronome (Graphics&, Rectangle<float> area);
    String metronomeState() const;
    void repaintDesign (Rectangle<float> designArea);
    static Rectangle<float> metronomeArea (float w)  { return { w * 0.5f + 230.0f, 200.0f, 350.0f, 84.0f }; }   // right of the scene pill

    ChainEngine& engine;
    FootController& foot;
    String lastSignature, lastMetronome;
    float shownLevel = 0.0f, shownCpu = 0.0f;
};
