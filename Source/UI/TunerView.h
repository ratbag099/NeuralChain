#pragma once
#include "Common.h"
#include "Audio/Tuner.h"
#include "UI/Widgets.h"

/** Full-screen tuner, readable from the floor: huge note name, a cents bar, the frequency.
    The output is muted while it is open. Tap anywhere (or any footswitch) to close. */
class TunerView final : public Component,
                        private Timer
{
public:
    TunerView();

    std::function<void()> onClose;

    void visibilityChanged() override;
    void paint (Graphics&) override;
    void mouseUp (const MouseEvent&) override   { if (onClose) onClose(); }

private:
    void timerCallback() override;

    Tuner::Reading reading;
    float shownCents = 0.0f;
    uint32 lastValidMs = 0;
};

/** The preset library: 32 banks of 4. Tap a preset to load it - or, with SAVE HERE / DELETE selected, to save the
    current sound into that slot / delete it. */
class PresetsPanel final : public Component
{
public:
    PresetsPanel();
    ~PresetsPanel() override;

    std::function<String (int)> getName;            // "" = empty slot
    std::function<int()> getCurrent;
    std::function<void (int)> onLoad, onSaveHere, onDelete;
    std::function<void()> onPluginPresets;

    void refresh();
    void resized() override;
    void paint (Graphics&) override;

private:
    class Slot;
    SegmentedControl action { { "TAP TO LOAD", "SAVE HERE", "DELETE" } };
    BarButton pluginPresetsButton { "FROM PLUGIN PRESETS" };
    struct Holder final : public Component { void paint (Graphics&) override; };

    Viewport view;
    Holder holder;
    OwnedArray<Slot> slots;
};
