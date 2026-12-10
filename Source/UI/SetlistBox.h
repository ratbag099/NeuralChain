#pragma once
#include "Common.h"
#include "Presets/Setlists.h"
#include "UI/Widgets.h"

/** SETLISTS: pick / make / rename / delete setlists and put presets in playing order. Opens as a call-out (menu:
    Setlists, or a long press of a footswitch in SETLIST mode). The SETLIST footswitch mode plays the active one. */
class SetlistBox final : public Component,
                         private ListBoxModel
{
public:
    explicit SetlistBox (Setlists&);
    ~SetlistBox() override;

    std::function<int()> getCurrentPreset;               // the preset slot that is loaded
    std::function<String (int slot)> getPresetName;      // "" for an empty slot
    std::function<void (int pos)> onPlaySong;            // load song pos of the active setlist

    void resized() override;
    void paint (Graphics&) override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const MouseEvent&) override;
    void selectedRowsChanged (int) override        { refresh(); }
    void paintOverChildren (Graphics&) override;

    void refresh();
    void showSetlistMenu();
    void askName (const String& title, const String& initial, std::function<void (const String&)> done);
    int selectedSong() const                              { return songs.getSelectedRow(); }

    Setlists& setlists;
    BarButton setlistButton { "SETLIST" };
    ListBox songs;
    BarButton addButton { "ADD CURRENT PRESET" }, removeButton { "REMOVE" };
    BarButton upButton { "UP" }, downButton { "DOWN" }, playButton { "PLAY" };
    Rectangle<int> titleArea, hintArea;
};
