#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Control/FootController.h"
#include "UI/KnobComponent.h"
#include "UI/Widgets.h"

/** Top of the screen: menu, previous / next preset, BANK · PRESET and the big preset name (readable from a few
    metres), the one GATE and the one TRANSPOSE. */
class HeaderBar final : public Component,
                        private Timer
{
public:
    static constexpr int height = 136;

    explicit HeaderBar (ChainEngine&);
    ~HeaderBar() override;

    void setPreset (const String& location, const String& name, bool edited);
    const String& getLocation() const noexcept      { return location; }
    const String& getName() const noexcept          { return name; }
    /** Re-reads gate / transpose from the engine (after a preset was loaded). */
    void syncFromEngine();

    std::function<void()> onMenu, onPrevious, onNext, onPresetName;

    void resized() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void timerCallback() override;

    ChainEngine& engine;
    BarButton menuButton { {} }, prevButton { {} }, nextButton { {} };
    RoundToggle gatePower { "gate" };
    std::unique_ptr<KnobComponent> gateKnob, transposeKnob;
    Rectangle<int> nameArea, gatePill, transposePill;
    String location, name;
    bool edited = false, gateWasOpen = false;
};

/** One of the six footswitches, mirroring the hardware (tap / hold work the same on screen). */
class FootswitchButton final : public Component
{
public:
    FootswitchButton (FootController&, int index);

    void update();
    void paint (Graphics&) override;
    void mouseDown (const MouseEvent&) override;
    void mouseUp (const MouseEvent&) override;

private:
    FootController& foot;
    const int index;
    FootController::SwitchInfo info;
};

/** Bottom of the screen: footswitch mode, metronome, master level, the drawers and the six footswitches. */
class FooterBar final : public Component,
                        private ChangeListener,
                        private Timer
{
public:
    /** Output peak (linear, with release) and audio CPU load (0..1) as the footer shows them. */
    float getShownLevel() const noexcept    { return jmax (meter[0], meter[1]); }
    float getShownCpu() const noexcept      { return cpu; }
    static constexpr int height = 196;
    enum Drawer { presets = 0, plugins, midi, audio, numDrawers };

    FooterBar (ChainEngine&, FootController&);
    ~FooterBar() override;

    void setActiveDrawer (int drawerOrMinusOne);

    std::function<void (int)> onDrawer;
    std::function<void()> onFullscreen, onMaster, onCpu, onMetronome;

    void resized() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;

    ChainEngine& engine;
    FootController& foot;
    SegmentedControl modes { { "SCENES", "STOMPS", "PRESETS", "LOOPER", "SETLIST" } };   // in FootController::Mode order
    BarButton clickButton { "CLICK 120", true }, clickMenuButton { {} };   // metronome start / stop + its settings
    OwnedArray<BarButton> drawerButtons;
    BarButton fullscreenButton { {} };
    BarButton muteButton { {}, true, Theme::danger };   // next to the master level: silences the output
    OwnedArray<FootswitchButton> switches;
    Rectangle<int> masterArea, cpuArea;
    float meter[2] = { 0.0f, 0.0f };
    float cpu = 0.0f;
};
