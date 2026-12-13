#pragma once
#include "Common.h"
#include "Presets/Setlists.h"
#include "UI/Widgets.h"

/** SETLISTS: pick / make / rename / delete setlists; songs in playing order on the left, the selected song's presets
    (up to four: footswitches 1-4) on the right. ADD PRESET... picks one from a searchable list of all presets. Opens as a call-out (menu: Setlists, or a long press of a footswitch
    in SETLIST mode). The SETLIST footswitch mode plays the active setlist. */
class SetlistBox final : public Component
{
public:
    explicit SetlistBox (Setlists&);
    ~SetlistBox() override;

    std::function<int()> getCurrentPreset;               // the preset slot that is loaded
    std::function<String (int slot)> getPresetName;      // "" for an empty slot
    std::function<void (int song, int index)> onPlay;    // load preset 'index' of song 'song' of the active setlist

    void resized() override;
    void paint (Graphics&) override;
    void paintOverChildren (Graphics&) override;

private:
    struct SongModel : ListBoxModel
    {
        explicit SongModel (SetlistBox& o) : owner (o) {}
        int getNumRows() override;
        void paintListBoxItem (int row, Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int) override;
        void listBoxItemDoubleClicked (int row, const MouseEvent&) override;
        SetlistBox& owner;
    };

    struct PresetModel : ListBoxModel
    {
        explicit PresetModel (SetlistBox& o) : owner (o) {}
        int getNumRows() override;
        void paintListBoxItem (int row, Graphics&, int width, int height, bool selected) override;
        void selectedRowsChanged (int) override     { owner.refresh(); }
        void listBoxItemDoubleClicked (int row, const MouseEvent&) override;
        SetlistBox& owner;
    };

    void refresh();
    void showSetlistMenu();
    void askName (const String& title, const String& initial, std::function<void (const String&)> done);
    String songTitle (int song) const;
    int selectedSong() const                              { return songs.getSelectedRow(); }
    int selectedPreset() const                            { return presets.getSelectedRow(); }
    void play (int song, int index);
    void showChooser();
    void addFromChooser (int slot);
    void closeChooser();

    class Chooser;
    std::unique_ptr<Chooser> chooser;
    Rectangle<int> presetsColumn;

    Setlists& setlists;
    SongModel songModel { *this };
    PresetModel presetModel { *this };

    BarButton setlistButton { "SETLIST" };
    ListBox songs, presets;
    BarButton newSongButton { "NEW SONG" }, renameSongButton { "RENAME" }, removeSongButton { "REMOVE" };
    BarButton songUpButton { "UP" }, songDownButton { "DOWN" };
    BarButton browsePresetButton { "ADD PRESET..." }, addPresetButton { "ADD CURRENT" }, removePresetButton { "REMOVE" };
    BarButton presetUpButton { "UP" }, presetDownButton { "DOWN" }, playButton { "PLAY" };
    Rectangle<int> titleArea, songsTitle, presetsTitle, hintArea;
};
