#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "Control/FootController.h"
#include "UI/KnobComponent.h"
#include "UI/Widgets.h"

/** Top of the screen: menu, previous / next preset, BANK · PRESET and the big preset name (readable from a few
    metres). On the right: the metronome (CLICK, its settings), MUTE, the master level with its meter and the CPU. */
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
    /** Called after a preset was loaded (refreshes what the header shows from the engine). */
    void syncFromEngine();

    /** Output peak (linear, with release) and audio CPU load (0..1) as the header shows them. */
    float getShownLevel() const noexcept            { return jmax (meter[0], meter[1]); }
    float getShownCpu() const noexcept              { return cpu; }

    std::function<void()> onMenu, onPrevious, onNext, onPresetName;
    std::function<void()> onMaster, onCpu, onMetronome;

    void resized() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void timerCallback() override;

    /** A name wider than its row scrolls like a ticker: 1 s still at the start, glides to the end, 1 s still, glides
        back - over and over. The font is never shrunk. */
    Rectangle<float> nameRowArea() const;
    float nameOverflow() const;
    void stepTicker();

    ChainEngine& engine;
    BarButton menuButton { {} }, prevButton { {} }, nextButton { {} };
    BarButton clickButton { "CLICK 120", true }, clickMenuButton { {} };   // metronome start / stop + its settings
    BarButton muteButton { {}, true, Theme::danger };                      // silences the output
    Rectangle<int> nameArea, panelArea, masterArea, cpuArea;
    String location, name;
    bool edited = false;
    float meter[2] = { 0.0f, 0.0f };
    float cpu = 0.0f;

    float nameWidth = 0.0f;           // the name at its display size
    float tickerOffset = 0.0f;        // how far the name is scrolled left
    double tickerStartMs = 0.0;       // when the current cycle began (a new name starts from the left)
    VBlankAttachment tickerVBlank { this, [this] { stepTicker(); } };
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

/** The footswitch modes (SCENES, STOMPS, PRESETS, LOOPER, SETLIST) as five thin strips of colour. The selected one
    is wide and carries the name; changing mode animates the strips (the old one shrinks, the new one grows). */
class ModeStrips final : public Component,
                         private Timer
{
public:
    ModeStrips();

    static StringArray names();
    static Colour colourFor (int mode);

    void setMode (int mode, bool animate = true);
    int getMode() const noexcept            { return selected; }

    std::function<void (int)> onPick;       // a strip was tapped

    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override;

private:
    void timerCallback() override;
    std::array<Rectangle<float>, 5> stripAreas() const;

    int selected = 0;
    std::array<float, 5> grow { { 1.0f, 0.0f, 0.0f, 0.0f, 0.0f } };   // 0 = thin strip, 1 = wide strip with the name
};

/** Bottom of the screen: the mode strips and the six footswitches. */
class FooterBar final : public Component,
                        private ChangeListener,
                        private Timer
{
public:
    static constexpr int height = 220;

    FooterBar (ChainEngine&, FootController&);
    ~FooterBar() override;

    /** The footswitch mode changed (from the pedal, a hold or a tap on a strip) - not called for the first state. */
    std::function<void (int mode)> onModeChanged;

    void resized() override;
    void paint (Graphics&) override;

private:
    void changeListenerCallback (ChangeBroadcaster*) override;
    void timerCallback() override;

    ChainEngine& engine;
    FootController& foot;
    ModeStrips strips;
    OwnedArray<FootswitchButton> switches;
    int lastMode = -1;
};
