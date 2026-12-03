#pragma once
#include "Common.h"
#include "Online/Tone3000.h"
#include "UI/Widgets.h"

/** Browse TONE3000 inside the app (captures panel, TONE3000 button): sign in with a code, search / trending, pick a
    tone, pick one of its models - it is downloaded into the captures folder and loaded on the block.

    TONE3000's design rules: the TONE3000 name at the entry point, the creator on every tone, and a lasting link to the
    full catalogue on tone3000.com. */
class Tone3000Panel final : public Component, private Timer
{
public:
    Tone3000Panel();
    ~Tone3000Panel() override;

    /** ir = cabinet IRs (format "ir"), otherwise NAM captures. 'folder' = where downloads go (a TONE3000 sub-folder). */
    /** use: 0 any, 1 amp block (amp / full-rig captures), 2 pedal block (pedal / outboard captures). */
    void show (bool ir, const File& folder, int use = 0);

    std::function<void (const File&)> onPick;
    std::function<void (const String&)> onMessage;

    void resized() override;
    void paint (Graphics&) override;

private:
    class Row;
    enum class View { signedOut, code, tones, models };

    void timerCallback() override;      // search after typing stops
    void runSearch (bool more);
    void openTone (const Tone3000::Tone&);
    void downloadModel (const Tone3000::Model&);
    void setView (View);
    void rebuildRows();
    void layoutRows();
    File fileFor (const Tone3000::Model&) const;

    bool ir = false;
    int use = -1;
    StringArray gearKeys;
    File folder;
    View view = View::signedOut;
    Tone3000::Query query;
    std::vector<Tone3000::Tone> tones;
    std::vector<Tone3000::Model> models;
    Tone3000::Tone current;
    int totalPages = 0;
    bool busy = false;
    String status, userCode, verifyUrl;
    int requestId = 0;

    TextEditor search;
    SegmentedControl gear { { "ALL", "AMP", "FULL RIG", "PEDAL", "OUTBOARD" } };
    SegmentedControl arch { { "A2", "A1" } };
    std::map<String, Image> images;      // tone pictures by URL (empty image = none / loading)
    BarButton favButton { String (CharPointer_UTF8 ("\xe2\x98\x85 FAVOURITES")), true };
    BarButton signInButton { "SIGN IN TO TONE3000" }, cancelButton { "CANCEL" }, signOutButton { "SIGN OUT" },
              backButton { "BACK" }, moreButton { "MORE" }, catalogButton { "FULL CATALOGUE ON TONE3000" }, openPageButton { "OPEN ON TONE3000" };
    Viewport viewport;
    Component holder;
    OwnedArray<Row> rows;
    Rectangle<int> headerArea, statusArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tone3000Panel)
};
