#pragma once
#include "Common.h"
#include "Audio/ChainEngine.h"
#include "UI/Widgets.h"

/** Horizontal level bar for touch: drag or tap anywhere on it. Value 0 - 1. */
class LevelBar final : public Component
{
public:
    std::function<void (float)> onChange;
    std::function<String (float)> textFor;

    void setValue (float v)                         { value = jlimit (0.0f, 1.0f, v); repaint(); }
    float getValue() const noexcept                 { return value; }

    void paint (Graphics&) override;
    void mouseDown (const MouseEvent& e) override   { mouseDrag (e); }
    void mouseDrag (const MouseEvent&) override;

private:
    float value = 0.5f;
};

/** Metronome settings in a call-out: start / stop, BPM (+/-, TAP), beats per bar, sound, accent, level, output pair,
    SAVE IN PRESET / LOAD FROM PRESET. */
class MetronomeBox final : public Component, private Timer
{
public:
    explicit MetronomeBox (ChainEngine&);

    void resized() override;
    void paint (Graphics&) override;

private:
    void timerCallback() override;
    void changed();          // global settings saved, or the preset marked as edited
    void refresh();
    void nudge (double delta);

    ChainEngine& engine;
    BarButton startButton { "START", true, Theme::accent }, tapButton { "TAP" };
    OwnedArray<BarButton> nudges;
    SegmentedControl beats { { "2", "3", "4", "5", "6", "7" } };
    SegmentedControl sound { { "SOFT", "WOOD", "BRIGHT" } };
    BarButton accentButton { "ACCENT 1", true };
    LevelBar level;
    SegmentedControl output { { "MAIN", "OUT 3/4", "OUT 5/6", "OUT 7/8" } };
    BarButton inPresetButton { "SAVE IN PRESET", true }, fromPresetButton { "LOAD FROM PRESET" };
    Rectangle<int> bpmArea, labelArea[4];
    String lastBpmText;
};

/** Looper and output recording in a call-out: transport, level, save / load loops, record the output. */
class LooperBox final : public Component, private Timer
{
public:
    LooperBox();

    std::function<void()> onSaveLoop, onToggleRecording, onShowLibrary;   // onShowLibrary: all saved loops, to jam to
    std::function<void (const String&)> onMessage;

    void resized() override;
    void paint (Graphics&) override;

private:
    void timerCallback() override;
    void refresh();
    void rebuildLibrary();

    BarButton lockButton { "LOCK TO TEMPO", true }, syncButton { "SYNC TO CLICK", true };
    SegmentedControl maxLength { { "90 S", "3 MIN", "5 MIN" } };   // longest loop (memory: see Looper)
    SegmentedControl joinLength { { "4 MS", "10 MS", "25 MS", "50 MS" } };          // loop join crossfade
    SegmentedControl endTrim { { "-40", "-20", "-10", "0", "+10", "+20" } };     // end trim, ms (free loops)
    Rectangle<int> maxLabel, joinLabel, trimLabel;
    OwnedArray<BarButton> library;   // the latest saved loops: tap to load
    BarButton mainButton { "REC" }, stopButton { "STOP" }, undoButton { "UNDO" }, redoButton { "REDO" }, clearButton { "CLEAR" };
    LevelBar level;
    BarButton saveButton { "SAVE LOOP" }, loadButton { "ALL LOOPS / JAM" }, loopFolderButton { "LOOP FOLDER" };
    BarButton recordButton { "RECORD OUTPUT", true, Theme::danger }, recFolderButton { "RECORDINGS" };
    std::unique_ptr<FileChooser> chooser;
    Rectangle<int> statusArea, levelLabel, recordArea, libraryLabel;
    String statusText, recordText;
};
