#include "UI/SetlistBox.h"
#include "UI/Overlay.h"
#include "Presets/PresetLibrary.h"
#include "UI/TouchMenu.h"

/** All saved presets with a search field, over the song's presets column: tap one to add it to the song. */
class SetlistBox::Chooser final : public Component,
                                  private ListBoxModel
{
public:
    explicit Chooser (SetlistBox& o) : owner (o)
    {
        search.setTextToShowWhenEmpty ("Search presets...", Theme::dim);
        search.setFont (Theme::font (19.0f));
        search.setIndents (12, 12);
        search.onTextChange = [this] { filter(); };
        search.onEscapeKey = [this] { owner.closeChooser(); };
        addAndMakeVisible (search);

        list.setModel (this);
        list.setRowHeight (52);
        list.setRowSelectedOnMouseDown (false);   // a swipe through the list does not add a preset
        list.setColour (ListBox::backgroundColourId, Theme::sunken);
        list.setColour (ListBox::outlineColourId, Theme::outline);
        list.setOutlineThickness (1);
        addAndMakeVisible (list);

        cancel.setFontSize (16.0f);
        cancel.onClick = [this] { owner.closeChooser(); };
        addAndMakeVisible (cancel);

        filter();
    }

    void focus()                                { search.grabKeyboardFocus(); }

    void resized() override
    {
        auto r = getLocalBounds();
        titleArea = r.removeFromTop (22);
        r.removeFromTop (6);
        search.setBounds (r.removeFromTop (52));
        r.removeFromTop (8);
        cancel.setBounds (r.removeFromBottom (52));
        r.removeFromBottom (10);
        list.setBounds (r);
    }

    void paint (Graphics& g) override
    {
        g.fillAll (Theme::panel);
        drawFittedLine (g, "ADD A PRESET - TAP ONE (" + String (matches.size()) + ")", titleArea.toFloat(), Justification::centredLeft,
                        Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::accentInk);
    }

    void paintOverChildren (Graphics& g) override
    {
        if (matches.isEmpty())
            drawWrappedLines (g, search.isEmpty() ? String ("No saved presets yet") : "No preset matches \"" + search.getText().trim() + "\"",
                              list.getBounds().toFloat().withHeight (60.0f).reduced (16.0f, 0.0f), Justification::centredLeft,
                              Theme::font (17.0f), Theme::faint, 1);
    }

private:
    void filter()
    {
        matches.clear();
        const auto words = StringArray::fromTokens (search.getText().trim(), " ", "");
        for (int i = 0; i < PresetLibrary::numPresets; ++i)
        {
            const auto name = owner.getPresetName ? owner.getPresetName (i) : String();
            if (name.isEmpty())
                continue;

            const auto text = name + " " + PresetLibrary::shortLocation (i);
            bool all = true;
            for (auto& w : words)
                all = all && text.containsIgnoreCase (w);
            if (all)
                matches.add (i);
        }
        list.updateContent();
        list.repaint();
        repaint();
    }

    int getNumRows() override                   { return matches.size(); }

    void paintListBoxItem (int row, Graphics& g, int width, int height, bool) override
    {
        if (! isPositiveAndBelow (row, matches.size()))
            return;

        const int slot = matches[row];
        auto r = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (16.0f, 0.0f);
        g.setColour (Theme::divider);
        g.fillRect (Rectangle<float> (0.0f, (float) height - 1.0f, (float) width, 1.0f));
        drawFittedLine (g, PresetLibrary::shortLocation (slot), r.removeFromLeft (56.0f), Justification::centredLeft,
                        Theme::font (15.0f, true), Theme::faint);
        drawWrappedLines (g, owner.getPresetName ? owner.getPresetName (slot) : String(), r, Justification::centredLeft,
                          Theme::font (18.0f, true), Theme::text, 1);
    }

    void listBoxItemClicked (int row, const MouseEvent&) override
    {
        if (isPositiveAndBelow (row, matches.size()))
            owner.addFromChooser (matches[row]);
    }

    SetlistBox& owner;
    TextEditor search;
    ListBox list;
    BarButton cancel { "CANCEL" };
    Array<int> matches;
    Rectangle<int> titleArea;
};

/** GET READY: what is being loaded and what is wrong, over the song's presets column. */
class SetlistBox::ReadyPanel final : public Component,
                                     private Timer
{
public:
    explicit ReadyPanel (SetlistBox& o) : owner (o)
    {
        close.setFontSize (16.0f);
        close.onClick = [this] { owner.closeReady(); };
        addAndMakeVisible (close);
        timerCallback();
        startTimerHz (5);
    }

    void resized() override             { close.setBounds (getLocalBounds().removeFromBottom (52)); }

    void paint (Graphics& g) override
    {
        g.fillAll (Theme::panel);
        auto r = getLocalBounds().toFloat();
        r.removeFromBottom (62.0f);

        drawFittedLine (g, "GET READY", r.removeFromTop (22.0f), Justification::centredLeft,
                        Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::accentInk);
        r.removeFromTop (10.0f);

        const bool allLoaded = status.loaded >= status.needed;
        const bool good = ! status.busy && ! status.stale && allLoaded && status.problems.isEmpty() && status.numPresets > 0;
        String title, detail;
        if (status.stale)
        {
            title = "The setlist changed";
            detail = "Press GET READY again.";
        }
        else if (status.busy)
        {
            title = "Loading plugins " + String (status.loaded) + " / " + String (status.needed);
            detail = "Footswitches and screen stall for a few seconds at a time. Wait until this is done.";
        }
        else if (good)
        {
            title = "Ready to play";
            detail = String (status.numPresets) + (status.numPresets == 1 ? " preset" : " presets")
                     + " checked, every plugin is loaded. It stays loaded until you quit.";
        }
        else if (status.numPresets == 0 && status.problems.isEmpty())
        {
            title = "Nothing to load";
            detail = "This setlist has no songs yet.";
        }
        else
        {
            title = status.problems.isEmpty() ? String ("Not everything is loaded") : "Check these " + String (status.problems.size());
            detail = allLoaded ? "Everything else is loaded." : "Press GET READY to try again.";
        }

        drawFittedLine (g, title, r.removeFromTop (34.0f), Justification::centredLeft, Theme::font (26.0f, true),
                        good ? Theme::accentInk : (status.busy ? Theme::text : Theme::warn));
        r.removeFromTop (6.0f);
        auto bar = r.removeFromTop (10.0f);
        g.setColour (Theme::divider);
        g.fillRoundedRectangle (bar, 5.0f);
        g.setColour (Theme::accent);
        if (status.needed > 0)
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, (float) status.loaded / (float) status.needed)), 5.0f);
        r.removeFromTop (10.0f);
        drawWrappedLines (g, detail, r.removeFromTop (48.0f), Justification::topLeft, Theme::font (17.0f), Theme::text2, 2, 23.0f);
        r.removeFromTop (8.0f);

        constexpr float rowHeight = 46.0f;
        const int fit = jmax (1, (int) (r.getHeight() / rowHeight));
        const int n = status.problems.size();
        for (int i = 0; i < jmin (n, fit); ++i)
        {
            const bool more = i == fit - 1 && n > fit;
            drawWrappedLines (g, more ? "... and " + String (n - i) + " more (all of them are in the log)" : status.problems[i],
                              r.removeFromTop (rowHeight), Justification::topLeft, Theme::font (16.0f, true), Theme::warn, 2, 21.0f);
        }
    }

private:
    void timerCallback() override
    {
        if (owner.getReadyStatus)
            status = owner.getReadyStatus();
        repaint();
    }

    SetlistBox& owner;
    ReadyStatus status;
    BarButton close { "CLOSE" };
};

SetlistBox::SetlistBox (Setlists& s) : setlists (s)
{
    readyButton.setFontSize (18.0f);
    readyButton.setFilled (true);
    readyButton.onClick = [this] { showReady(); };
    addAndMakeVisible (readyButton);

    setlistButton.setFontSize (18.0f);
    setlistButton.onClick = [this] { showSetlistMenu(); };
    addAndMakeVisible (setlistButton);

    songs.setModel (&songModel);
    presets.setModel (&presetModel);
    for (auto* l : { &songs, &presets })
    {
        l->setRowHeight (48);
        l->setColour (ListBox::backgroundColourId, Theme::sunken);
        l->setColour (ListBox::outlineColourId, Theme::outline);
        l->setOutlineThickness (1);
        addAndMakeVisible (*l);
    }

    for (auto* b : { &newSongButton, &renameSongButton, &removeSongButton, &songUpButton, &songDownButton,
                     &browsePresetButton, &addPresetButton, &removePresetButton, &presetUpButton, &presetDownButton, &playButton })
    {
        b->setFontSize (16.0f);
        addAndMakeVisible (*b);
    }
    playButton.setFilled (true);

    // --- songs
    newSongButton.onClick = [this]
    {
        askName ("New song", "Song " + String (setlists.getNumSongs() + 1), [safe = SafePointer<SetlistBox> (this)] (const String& name)
        {
            if (safe == nullptr)
                return;
            // after the selected song (or at the end), starting with the preset that is loaded
            const int sel = safe->selectedSong();
            const int at = safe->setlists.addSong (name, sel >= 0 ? sel + 1 : -1);
            if (safe->getCurrentPreset)
                safe->setlists.addPreset (at, safe->getCurrentPreset());
            safe->songs.updateContent();
            safe->songs.selectRow (at);
            safe->refresh();
        });
    };
    renameSongButton.onClick = [this]
    {
        const int sel = selectedSong();
        if (setlists.getSong (sel) == nullptr)
            return;
        askName ("Rename song", songTitle (sel), [safe = SafePointer<SetlistBox> (this), sel] (const String& name)
        {
            if (safe != nullptr)
            {
                safe->setlists.renameSong (sel, name);
                safe->refresh();
            }
        });
    };
    removeSongButton.onClick = [this]
    {
        const int sel = selectedSong();
        setlists.removeSong (sel);
        songs.updateContent();
        songs.selectRow (jmin (sel, setlists.getNumSongs() - 1));
        refresh();
    };
    songUpButton.onClick = [this]
    {
        const int sel = selectedSong();
        setlists.moveSong (sel, -1);
        songs.selectRow (jmax (0, sel - 1));
        refresh();
    };
    songDownButton.onClick = [this]
    {
        const int sel = selectedSong();
        setlists.moveSong (sel, 1);
        songs.selectRow (jmin (setlists.getNumSongs() - 1, sel + 1));
        refresh();
    };

    // --- presets of the selected song
    browsePresetButton.onClick = [this] { showChooser(); };
    addPresetButton.onClick = [this]
    {
        const int song = selectedSong();
        if (getCurrentPreset && setlists.addPreset (song, getCurrentPreset()))
            presets.selectRow (setlists.getSong (song) != nullptr ? (int) setlists.getSong (song)->presets.size() - 1 : -1);
        refresh();
    };
    removePresetButton.onClick = [this]
    {
        const int sel = selectedPreset();
        setlists.removePreset (selectedSong(), sel);
        presets.updateContent();
        presets.selectRow (jmax (0, sel - 1));
        refresh();
    };
    presetUpButton.onClick = [this]
    {
        const int sel = selectedPreset();
        setlists.movePreset (selectedSong(), sel, -1);
        presets.selectRow (jmax (0, sel - 1));
        refresh();
    };
    presetDownButton.onClick = [this]
    {
        const int sel = selectedPreset();
        setlists.movePreset (selectedSong(), sel, 1);
        presets.selectRow (jmin (Setlists::maxPresetsPerSong - 1, sel + 1));
        refresh();
    };
    playButton.onClick = [this] { play (selectedSong(), jmax (0, selectedPreset())); };

    setSize (900, 620);
    songs.selectRow (jmax (0, setlists.getPosition()));
    refresh();
}

SetlistBox::~SetlistBox()
{
    songs.setModel (nullptr);
    presets.setModel (nullptr);
}

String SetlistBox::songTitle (int song) const
{
    const auto* s = setlists.getSong (song);
    if (s == nullptr)
        return {};
    if (s->name.isNotEmpty())
        return s->name;
    const auto first = ! s->presets.empty() && getPresetName ? getPresetName (s->presets.front()) : String();
    return first.isNotEmpty() ? first : "Song " + String (song + 1);
}

void SetlistBox::play (int song, int index)
{
    if (onPlay && setlists.getPreset (song, index) >= 0)
        onPlay (song, index);
    songs.repaint();
    presets.repaint();
}

void SetlistBox::showChooser()
{
    if (setlists.getSong (selectedSong()) == nullptr)
        return;

    chooser = std::make_unique<Chooser> (*this);
    addAndMakeVisible (*chooser);
    chooser->setBounds (presetsColumn);
    chooser->focus();
}

void SetlistBox::showReady()
{
    if (onGetReady)
        onGetReady();

    chooser.reset();
    readyPanel = std::make_unique<ReadyPanel> (*this);
    addAndMakeVisible (*readyPanel);
    readyPanel->setBounds (presetsColumn);
}

void SetlistBox::closeReady()
{
    // called from the panel's own click: delete it after the click has finished
    MessageManager::callAsync ([safe = SafePointer<SetlistBox> (this)]
    {
        if (safe != nullptr)
            safe->readyPanel.reset();
    });
}

void SetlistBox::addFromChooser (int slot)
{
    const int song = selectedSong();
    if (setlists.addPreset (song, slot))
    {
        presets.updateContent();
        presets.selectRow (setlists.getSong (song) != nullptr ? (int) setlists.getSong (song)->presets.size() - 1 : -1);
    }
    closeChooser();
    refresh();
}

void SetlistBox::closeChooser()
{
    // called from the chooser's own click: delete it after the click has finished
    MessageManager::callAsync ([safe = SafePointer<SetlistBox> (this)]
    {
        if (safe != nullptr)
            safe->chooser.reset();
    });
}

void SetlistBox::refresh()
{
    setlistButton.setButtonText (setlists.getActive().name + String (CharPointer_UTF8 ("  \xe2\x96\xbe")));

    const int song = selectedSong();
    const auto* s = setlists.getSong (song);
    const int numSongs = setlists.getNumSongs();
    renameSongButton.setEnabled (s != nullptr);
    removeSongButton.setEnabled (s != nullptr);
    songUpButton.setEnabled (s != nullptr && song > 0);
    songDownButton.setEnabled (s != nullptr && song < numSongs - 1);

    const int numPresets = s != nullptr ? (int) s->presets.size() : 0;
    const int p = selectedPreset();
    const bool hasPreset = isPositiveAndBelow (p, numPresets);
    addPresetButton.setEnabled (s != nullptr && numPresets < Setlists::maxPresetsPerSong);
    browsePresetButton.setEnabled (addPresetButton.isEnabled());
    removePresetButton.setEnabled (hasPreset);
    presetUpButton.setEnabled (hasPreset && p > 0);
    presetDownButton.setEnabled (hasPreset && p < numPresets - 1);
    playButton.setEnabled (numPresets > 0);

    songs.updateContent();
    presets.updateContent();
    songs.repaint();
    presets.repaint();
    repaint();
}

void SetlistBox::showSetlistMenu()
{
    PopupMenu m;
    m.addSectionHeader ("Setlists");
    for (int i = 0; i < setlists.getNumSetlists(); ++i)
        m.addItem (100 + i, setlists.getSetlist (i).name + "  (" + String ((int) setlists.getSetlist (i).songs.size()) + " songs)",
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
            safe->songs.selectRow (jmax (0, sl.getPosition()));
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
    AppOverlay::askText (*this, title, {}, initial, [done = std::move (done)] (const String& name)
    {
        if (name.isNotEmpty())
            done (name.substring (0, 40));
    }, 40);
}

//==============================================================================
static void paintRowBackground (Graphics& g, Rectangle<float> r, bool selected, bool playing)
{
    if (! selected && ! playing)
        return;

    g.setColour (selected ? Theme::accent.withAlpha (0.18f) : Theme::control);
    g.fillRoundedRectangle (r, 9.0f);
    if (playing)
    {
        g.setColour (Theme::accent);
        g.drawRoundedRectangle (r.reduced (0.75f), 9.0f, 1.5f);
    }
}

int SetlistBox::SongModel::getNumRows()
{
    return owner.setlists.getNumSongs();
}

void SetlistBox::SongModel::paintListBoxItem (int row, Graphics& g, int width, int height, bool selected)
{
    const auto* s = owner.setlists.getSong (row);
    if (s == nullptr)
        return;

    auto r = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (6.0f, 3.0f);
    const bool playing = row == owner.setlists.getPosition();
    paintRowBackground (g, r, selected, playing);

    r.removeFromLeft (10.0f);
    drawFittedLine (g, String (row + 1), r.removeFromLeft (36.0f), Justification::centredLeft, Theme::font (18.0f, true), Theme::dim);
    const int n = (int) s->presets.size();
    drawFittedLine (g, n == 0 ? String ("no presets") : String (n) + (n == 1 ? " preset" : " presets"), r.removeFromRight (82.0f),
                    Justification::centredRight, Theme::font (15.0f), n == 0 ? Theme::accentInk : Theme::faint);
    drawFittedLine (g, owner.songTitle (row), r, Justification::centredLeft, Theme::font (19.0f, true), Theme::text);
}

void SetlistBox::SongModel::selectedRowsChanged (int)
{
    owner.presets.deselectAllRows();
    owner.presets.updateContent();
    owner.presets.selectRow (0);
    owner.refresh();
}

void SetlistBox::SongModel::listBoxItemDoubleClicked (int row, const MouseEvent&)
{
    owner.play (row, 0);
}

int SetlistBox::PresetModel::getNumRows()
{
    const auto* s = owner.setlists.getSong (owner.selectedSong());
    return s != nullptr ? (int) s->presets.size() : 0;
}

void SetlistBox::PresetModel::paintListBoxItem (int row, Graphics& g, int width, int height, bool selected)
{
    const int song = owner.selectedSong();
    const int slot = owner.setlists.getPreset (song, row);
    if (slot < 0)
        return;

    auto r = Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (6.0f, 3.0f);
    const bool playing = song == owner.setlists.getPosition() && owner.getCurrentPreset && owner.getCurrentPreset() == slot;
    paintRowBackground (g, r, selected, playing);

    r.removeFromLeft (10.0f);
    drawFittedLine (g, "SW " + String (row + 1), r.removeFromLeft (52.0f), Justification::centredLeft, Theme::font (15.0f, true), Theme::dim);
    drawFittedLine (g, PresetLibrary::shortLocation (slot), r.removeFromLeft (50.0f), Justification::centredLeft, Theme::font (15.0f, true), Theme::faint);
    if (playing)
        drawFittedLine (g, "PLAYING", r.removeFromRight (80.0f), Justification::centredRight,
                        Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::accentInk);
    const auto name = owner.getPresetName ? owner.getPresetName (slot) : String();
    drawFittedLine (g, name.isNotEmpty() ? name : String ("empty slot"), r, Justification::centredLeft,
                    Theme::font (18.0f, name.isNotEmpty()), name.isNotEmpty() ? Theme::text : Theme::faint);
}

void SetlistBox::PresetModel::listBoxItemDoubleClicked (int row, const MouseEvent&)
{
    owner.play (owner.selectedSong(), row);
}

//==============================================================================
void SetlistBox::resized()
{
    auto r = getLocalBounds().reduced (20, 16);
    titleArea = r.removeFromTop (24);
    r.removeFromTop (6);
    auto top = r.removeFromTop (52);
    readyButton.setBounds (top.removeFromRight (190));
    top.removeFromRight (12);
    setlistButton.setBounds (top);
    r.removeFromTop (12);

    hintArea = r.removeFromBottom (22);
    r.removeFromBottom (8);

    auto left = r.removeFromLeft (r.getWidth() / 2 - 10);
    r.removeFromLeft (20);
    auto right = r;

    // songs: list, then NEW SONG / RENAME / REMOVE and UP / DOWN
    songsTitle = left.removeFromTop (22);
    left.removeFromTop (6);
    auto songRow2 = left.removeFromBottom (52);
    left.removeFromBottom (10);
    auto songRow1 = left.removeFromBottom (52);
    left.removeFromBottom (12);
    songs.setBounds (left);

    const int w3 = (songRow1.getWidth() - 20) / 3;
    newSongButton.setBounds (songRow1.removeFromLeft (w3));
    songRow1.removeFromLeft (10);
    renameSongButton.setBounds (songRow1.removeFromLeft (w3));
    songRow1.removeFromLeft (10);
    removeSongButton.setBounds (songRow1);
    songUpButton.setBounds (songRow2.removeFromLeft (songRow2.getWidth() / 2 - 5));
    songRow2.removeFromLeft (10);
    songDownButton.setBounds (songRow2);

    // presets of the song: list, then ADD CURRENT PRESET / REMOVE and UP / DOWN / PLAY
    presetsColumn = right;
    presetsTitle = right.removeFromTop (22);
    right.removeFromTop (6);
    auto presetRow2 = right.removeFromBottom (52);
    right.removeFromBottom (10);
    auto presetRow1 = right.removeFromBottom (52);
    right.removeFromBottom (12);
    presets.setBounds (right);

    const int b3 = (presetRow1.getWidth() - 20) / 3;
    browsePresetButton.setBounds (presetRow1.removeFromLeft (b3));
    presetRow1.removeFromLeft (10);
    addPresetButton.setBounds (presetRow1.removeFromLeft (b3));
    presetRow1.removeFromLeft (10);
    removePresetButton.setBounds (presetRow1);
    const int w = (presetRow2.getWidth() - 20) / 3;
    presetUpButton.setBounds (presetRow2.removeFromLeft (w));
    presetRow2.removeFromLeft (10);
    presetDownButton.setBounds (presetRow2.removeFromLeft (w));
    presetRow2.removeFromLeft (10);
    playButton.setBounds (presetRow2);

    if (chooser != nullptr)
        chooser->setBounds (presetsColumn);
    if (readyPanel != nullptr)
        readyPanel->setBounds (presetsColumn);
}

void SetlistBox::paint (Graphics& g)
{
    const auto label = Theme::font (15.0f, true).withExtraKerningFactor (0.1f);
    drawFittedLine (g, "SETLISTS", titleArea.toFloat(), Justification::centredLeft, Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
    drawFittedLine (g, "SONGS", songsTitle.toFloat(), Justification::centredLeft, label, Theme::dim);
    const auto song = songTitle (selectedSong());
    drawFittedLine (g, song.isNotEmpty() ? "PRESETS OF " + song.toUpperCase() + "  (UP TO 4)" : String ("PRESETS"),
                    presetsTitle.toFloat(), Justification::centredLeft, label, Theme::dim);
    drawFittedLine (g, "Footswitch mode SETLIST: 1-4 = the song's presets (all kept loaded), 5 / 6 = previous / next song",
                    hintArea.toFloat(), Justification::centredLeft, Theme::font (15.0f), Theme::faint);
}

void SetlistBox::paintOverChildren (Graphics& g)
{
    if (readyPanel != nullptr || chooser != nullptr)
        return;

    // on top of the (empty) lists
    if (setlists.getNumSongs() == 0)
        drawFittedLine (g, "No songs - NEW SONG adds one", songs.getBounds().toFloat().withHeight (60.0f).reduced (16.0f, 0.0f),
                        Justification::centredLeft, Theme::font (17.0f), Theme::faint);
    else if (presetModel.getNumRows() == 0 && setlists.getSong (selectedSong()) != nullptr)
        drawFittedLine (g, "ADD PRESET... picks one, ADD CURRENT adds the loaded one", presets.getBounds().toFloat().withHeight (60.0f).reduced (16.0f, 0.0f),
                        Justification::centredLeft, Theme::font (17.0f), Theme::faint);
}
