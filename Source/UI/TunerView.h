#pragma once
#include "Common.h"
#include "Audio/Tuner.h"
#include "UI/Widgets.h"

/** Full-screen tuner, readable from the floor: an arc gauge (-50 .. +50 cents) with a pointer, the note huge in the
    middle, the neighbouring notes, and the strings of the guitar (6, 7 or 8, standard / drop / down-tuned) with the
    nearest one lit. A = 415 .. 466 Hz with - / +. The output is muted while it is open. Tap anywhere else (or any
    footswitch) to close. */
class TunerView final : public Component,
                        private Timer
{
public:
    TunerView();

    std::function<void()> onClose;

    /** MIDI notes of the strings, lowest first. tuning: 0 standard, 1 drop, 2 half step down, 3 whole step down,
        4 drop + half step down. */
    static std::vector<int> stringNotes (int numStrings, int tuning);
    static String tuningName (int numStrings, int tuning);
    static constexpr int numTunings = 5;

    void visibilityChanged() override;
    void paint (Graphics&) override;
    void resized() override;
    void mouseUp (const MouseEvent& e) override   { if (e.mouseWasClicked() && onClose) onClose(); }

private:
    void timerCallback() override;

    // drawn on a 1200 x 800 design surface, scaled uniformly and centred (like the stage view), so it sits in the
    // middle of a wider or taller screen instead of at its left / top edge
    static constexpr float designWidth = 1200.0f, designHeight = 800.0f;
    AffineTransform designTransform() const;

    void setReference (float hz);
    void setStrings (int n);
    void showTuningMenu();

    Tuner::Reading reading;
    float shownCents = 0.0f;
    uint32 lastValidMs = 0;
    int strings = 6, tuning = 0;

    BarButton refDown { "-" }, refUp { "+" }, tuningButton { "STANDARD" };
    SegmentedControl stringCount { { "6", "7", "8" } };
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
    std::function<void (int)> onLoad, onSaveHere, onDelete, onEditTags;
    std::function<void (int from, int to)> onMove;   // a preset dragged onto another slot (hold, then drag)
    std::function<void()> onPluginPresets;
    std::function<StringArray (int)> getTags;
    std::function<StringArray()> getAllTags;
    std::function<bool (int, const String& text, const String& tag)> matches;

    void refresh();
    void resized() override;
    void paint (Graphics&) override;

private:
    class Slot;
    void layoutSlots();
    void rebuildTagChips();
    bool filtering() const                          { return search.getText().trim().isNotEmpty() || tagFilter.isNotEmpty(); }

    SegmentedControl action { { "TAP TO LOAD", "SAVE HERE", "TAGS", "DELETE" } };
    BarButton pluginPresetsButton { "FROM PLUGIN PRESETS" };
    TextEditor search;
    OwnedArray<BarButton> tagChips;
    StringArray chipTags;
    String tagFilter;
    BarButton clearButton { "CLEAR" };
    struct Holder final : public Component
    {
        bool showBanks = true;
        void paint (Graphics&) override;
    };

    Viewport view;
    Holder holder;
    OwnedArray<Slot> slots;
    Rectangle<int> filterRow;
    int numMatches = 0;
    int dragFrom = -1, dragTo = -1;   // a preset being dragged to another slot (hold, then drag)
};
