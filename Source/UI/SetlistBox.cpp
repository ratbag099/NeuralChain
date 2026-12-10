#include "UI/SetlistBox.h"
#include "Presets/PresetLibrary.h"
#include "UI/TouchMenu.h"

SetlistBox::SetlistBox (Setlists& s) : setlists (s)
{
    setlistButton.setFontSize (18.0f);
    setlistButton.onClick = [this] { showSetlistMenu(); };
    addAndMakeVisible (setlistButton);

    songs.setModel (this);
    songs.setRowHeight (48);
    songs.setColour (ListBox::backgroundColourId, Theme::sunken);
    songs.setColour (ListBox::outlineColourId, Theme::outline);
    songs.setOutlineThickness (1);
    addAndMakeVisible (songs);

    for (auto* b : { &addButton, &removeButton, &upButton, &downButton, &playButton })
    {
        b->setFontSize (16.0f);
        addAndMakeVisible (*b);
    }
    playButton.setFilled (true);

    addButton.onClick = [this]
    {
        if (! getCurrentPreset)
            return;
        // after the selected song, or at the end
        const int sel = selectedSong();
        const int at = sel >= 0 ? sel + 1 : -1;
        setlists.addSong (getCurrentPreset(), at);
        songs.updateContent();
        songs.selectRow (at >= 0 ? at : setlists.getNumSongs() - 1);
        refresh();
    };
    removeButton.onClick = [this]
    {
        const int sel = selectedSong();
        setlists.removeSong (sel);
        songs.updateContent();
        songs.selectRow (jmin (sel, setlists.getNumSongs() - 1));
        refresh();
    };
    upButton.onClick = [this]
    {
        const int sel = selectedSong();
        setlists.moveSong (sel, -1);
        songs.updateContent();
        songs.selectRow (jmax (0, sel - 1));
        refresh();
    };
    downButton.onClick = [this]
    {
        const int sel = selectedSong();
        setlists.moveSong (sel, 1);
        songs.updateContent();
        songs.selectRow (jmin (setlists.getNumSongs() - 1, sel + 1));
        refresh();
    };
    playButton.onClick = [this]
    {
        if (onPlaySong && selectedSong() >= 0)
            onPlaySong (selectedSong());
        songs.repaint();
    };

    setSize (620, 600);
    songs.selectRow (setlists.getPosition());
    refresh();
}

SetlistBox::~SetlistBox()
{
    songs.setModel (nullptr);
}

void SetlistBox::refresh()
{
    setlistButton.setButtonText (setlists.getActive().name + String (CharPointer_UTF8 ("  \xe2\x96\xbe")));
    const int sel = selectedSong();
    const bool has = isPositiveAndBelow (sel, setlists.getNumSongs());
    removeButton.setEnabled (has);
    upButton.setEnabled (has && sel > 0);
    downButton.setEnabled (has && sel < setlists.getNumSongs() - 1);
    playButton.setEnabled (has);
    songs.updateContent();
    songs.repaint();
    repaint();
}

void SetlistBox::showSetlistMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Setlists");
    for (int i = 0; i < setlists.getNumSetlists(); ++i)
        m.addItem (100 + i, setlists.getSetlist (i).name + "  (" + String ((int) setlists.getSetlist (i).songs.size()) + ")",
                   true, i == setlists.getActiveIndex());
    m.addSeparator();
    m.addItem (1, "New setlist ...");
    m.addItem (2, "Rename this setlist ...");
    m.addItem (3, setlists.getNumSetlists() > 1 ? "Delete this setlist" : "Empty this setlist");

    TouchMenu::show (m, &setlistButton, [safe = SafePointer<SetlistBox> (this)] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& sl = safe->setlists;
        if (r >= 100)
        {
            sl.setActive (r - 100);
            safe->songs.selectRow (sl.getPosition());
            safe->refresh();
        }
        else if (r == 1)
        {
            safe->askName ("New setlist", "Setlist " + String (sl.getNumSetlists() + 1), [safe] (const String& name)
            {
                if (safe == nullptr)
                    return;
                safe->setlists.addSetlist (name);
                safe->songs.deselectAllRows();
                safe->refresh();
            });
        }
        else if (r == 2)
        {
            safe->askName ("Rename setlist", sl.getActive().name, [safe] (const String& name)
            {
                if (safe == nullptr)
                    return;
                safe->setlists.renameSetlist (safe->setlists.getActiveIndex(), name);
                safe->refresh();
            });
        }
        else if (r == 3)
        {
            sl.removeSetlist (sl.getActiveIndex());
            safe->songs.deselectAllRows();
            safe->refresh();
        }
    });
}

void SetlistBox::askName (const String& title, const String& initial, std::function<void (const String&)> done)
{
    auto* w = new AlertWindow (title, {}, MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", initial);
    w->addButton ("OK", 1, KeyPress (KeyPress::returnKey));
    w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
    w->enterModalState (true, ModalCallbackFunction::create ([w, done = std::move (done)] (int ok)
    {
        if (ok == 1)
            if (const auto name = w->getTextEditorContents ("name").trim().substring (0, 40); name.isNotEmpty())
                done (name);
    }), true);
}

int SetlistBox::getNumRows()
{
    return setlists.getNumSongs();
}

void SetlistBox::paintListBoxItem (int row, Graphics& g, int width, int height, bool selected)
{
    const int slot = setlists.getSong (row);
    if (slot < 0)
        return;

    auto r = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (6.0f, 3.0f);
    const bool playing = row == setlists.getPosition();
    if (selected || playing)
    {
        g.setColour (selected ? Theme::accent.withAlpha (0.18f) : Theme::control);
        g.fillRoundedRectangle (r, 9.0f);
        if (playing)
        {
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (r.reduced (0.75f), 9.0f, 1.5f);
        }
    }

    r.removeFromLeft (10.0f);
    drawFittedLine (g, String (row + 1), r.removeFromLeft (36.0f), Justification::centredLeft, Theme::font (18.0f, true), Theme::dim);
    drawFittedLine (g, PresetLibrary::shortLocation (slot), r.removeFromLeft (54.0f), Justification::centredLeft, Theme::font (15.0f, true), Theme::faint);
    const auto name = getPresetName ? getPresetName (slot) : String();
    if (playing)
        drawFittedLine (g, "PLAYING", r.removeFromRight (90.0f), Justification::centredRight, Theme::font (13.0f, true).withExtraKerningFactor (0.1f), Theme::accentInk);
    drawFittedLine (g, name.isNotEmpty() ? name : String ("empty slot"), r, Justification::centredLeft,
                    Theme::font (19.0f, name.isNotEmpty()), name.isNotEmpty() ? Theme::text : Theme::faint);
}

void SetlistBox::listBoxItemDoubleClicked (int row, const MouseEvent&)
{
    if (onPlaySong)
        onPlaySong (row);
    songs.repaint();
}

void SetlistBox::resized()
{
    auto r = getLocalBounds().reduced (20, 16);
    titleArea = r.removeFromTop (24);
    r.removeFromTop (6);
    setlistButton.setBounds (r.removeFromTop (52));
    r.removeFromTop (12);

    hintArea = r.removeFromBottom (22);
    r.removeFromBottom (8);
    auto row2 = r.removeFromBottom (52);
    r.removeFromBottom (10);
    auto row1 = r.removeFromBottom (52);
    r.removeFromBottom (12);
    songs.setBounds (r);

    addButton.setBounds (row1.removeFromLeft (row1.getWidth() * 2 / 3 - 5));
    row1.removeFromLeft (10);
    removeButton.setBounds (row1);

    const int w = (row2.getWidth() - 20) / 3;
    upButton.setBounds (row2.removeFromLeft (w));
    row2.removeFromLeft (10);
    downButton.setBounds (row2.removeFromLeft (w));
    row2.removeFromLeft (10);
    playButton.setBounds (row2);
}

void SetlistBox::paint (Graphics& g)
{
    drawFittedLine (g, "SETLISTS", titleArea.toFloat(), Justification::centredLeft,
                    Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
    drawFittedLine (g, "Footswitch mode SETLIST plays this list: 1-4 = songs, 5 / 6 = previous / next song",
                    hintArea.toFloat(), Justification::centredLeft, Theme::font (14.0f), Theme::faint);
}

void SetlistBox::paintOverChildren (Graphics& g)
{
    // on top of the (empty) list
    if (setlists.getNumSongs() == 0)
        drawFittedLine (g, "Empty - load a preset, then ADD CURRENT PRESET", songs.getBounds().toFloat().withHeight (60.0f).reduced (16.0f, 0.0f),
                        Justification::centredLeft, Theme::font (17.0f), Theme::faint);
}
