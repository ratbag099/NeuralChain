#pragma once
#include "Common.h"
#include "Audio/Looper.h"
#include "UI/Widgets.h"

/** Every saved loop, to jam to: a touch list (swipe to scroll), newest first, each row with its name, length, bars
    and tempo. Tap a row: the loop loads and plays (on the next bar when the looper is synced to the click), and -
    with TAKE THE LOOP'S TEMPO on - the tempo and beats per bar follow the loop, so the click and tempo-synced
    delays fit. STOP stops it, the bin deletes a loop (after asking). */
class LoopLibraryPanel final : public Component,
                               private Timer
{
public:
    LoopLibraryPanel();
    ~LoopLibraryPanel() override;

    /** Rereads the folder (when the drawer opens). */
    void refresh();

    std::function<void (const String&)> onMessage;
    std::function<void (const String& title, const String& message, const String& ok, std::function<void()>)> onConfirm;

    void resized() override;
    void paint (Graphics&) override;
    void visibilityChanged() override;

private:
    class Row;
    void timerCallback() override;
    void play (const File&);
    void layoutRows();

    std::vector<Looper::LoopInfo> loops;
    File playingFile;
    BarButton tempoButton { "TAKE THE LOOP'S TEMPO", true }, stopButton { "STOP" }, folderButton { "LOOP FOLDER" };
    Viewport view;
    Component holder;
    OwnedArray<Row> rows;
    std::unique_ptr<FileChooser> chooser;
    Rectangle<int> infoArea;
    String nowText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LoopLibraryPanel)
};
