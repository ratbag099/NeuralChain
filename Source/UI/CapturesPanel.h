#pragma once
#include "Common.h"
#include "UI/Widgets.h"
#include "UI/Tone3000Panel.h"

/** Picks the file a built-in block plays: NAM captures (.nam) or cabinet IRs (.wav) from a folder of your own -
    e.g. captures downloaded from TONE3000 - grouped by sub-folder, with a search box. */
class CapturesPanel final : public Component
{
public:
    enum class Kind { nam, ir };

    CapturesPanel();
    ~CapturesPanel() override;

    /** Rescans the folder for this kind of file. 'current' is highlighted. */
    void show (Kind, const File& current);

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
    File current;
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
