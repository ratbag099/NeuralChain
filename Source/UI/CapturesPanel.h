#pragma once
#include "Common.h"
#include <set>
#include "UI/Widgets.h"
#include "UI/Tone3000Panel.h"

/** Picks the file a built-in block plays: NAM captures (.nam) or cabinet IRs (.wav) from a folder of your own -
    e.g. captures downloaded from TONE3000 - grouped by sub-folder, with a search box. */
class CapturesPanel final : public Component
{
public:
    enum class Kind { nam, ir };
    /** Which NAM captures fit the block: an amp block takes amp / full-rig captures, a pedal block pedal captures. */
    enum class Use { any, amp, pedal };

    /** The gear type a .nam file says it is ("amp", "pedal", "amp_cab" ...; empty if not marked). Cached. */
    static String gearTypeOf (const File&);
    static bool fits (const String& gearType, Use);

    CapturesPanel();
    ~CapturesPanel() override;

    /** Rescans the folder for this kind of file. 'current' is highlighted. */
    void show (Kind, const File& current, Use = Use::any);

    std::function<void (const File&)> onPick;

    static File folderFor (Kind);
    static void setFolder (Kind, const File&);

    void resized() override;
    void paint (Graphics&) override;

private:
    class Row;
    void rescan();
    void filter();
    void layoutRows();
    void setOnline (bool);

    Kind kind = Kind::nam;
    Use use = Use::any;
    File current;
    int hiddenOther = 0;          // captures of the other kind (amp / pedal) left out
    std::set<File> unmarked;      // captures that do not say what they are: listed last
    bool online = false;
    Tone3000Panel onlinePanel;   // TONE3000: browse and download inside the app
    Array<File> files;
    bool truncated = false;

    TextEditor search;
    BarButton folderButton { "CHANGE FOLDER" }, fileButton { "OPEN FILE" }, webButton { "TONE3000", true };
    Viewport view;
    Component holder;
    OwnedArray<Row> rows;
    std::unique_ptr<FileChooser> chooser;
    Rectangle<int> infoArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CapturesPanel)
};
