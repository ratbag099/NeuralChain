#include "UI/LoopLibraryPanel.h"
#include "Settings/AppSettings.h"

namespace
{
    constexpr int rowH = 84, gap = 10, deleteW = 70;

    String mmss (double seconds)
    {
        const int s = roundToInt (seconds);
        return String (s / 60) + ":" + String (s % 60).paddedLeft ('0', 2);
    }

    String loopName (const File& f)
    {
        const auto n = f.getFileNameWithoutExtension();
        return n.startsWith ("Loop ") ? n.substring (5) : n;
    }
}

/** One saved loop: tap to jam, the cross on the right to delete. */
class LoopLibraryPanel::Row final : public Component
{
public:
    explicit Row (Looper::LoopInfo i) : info (std::move (i)) {}

    std::function<void()> onPlay, onDelete;
    bool playing = false;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool down = isMouseButtonDown() && ! overDelete;
        g.setColour (playing ? Theme::accent.withAlpha (0.16f) : (down ? Theme::accent.withAlpha (0.10f) : Theme::control));
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (playing || down ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r, 14.0f, playing ? 2.0f : 1.0f);

        // play symbol
        auto icon = r.removeFromLeft (rowH).reduced (20.0f);
        g.setColour (playing ? Theme::accent : Theme::text2);
        if (playing)
        {
            // "now playing": two bars
            g.fillRoundedRectangle (icon.withWidth (icon.getWidth() * 0.32f), 3.0f);
            g.fillRoundedRectangle (icon.withTrimmedLeft (icon.getWidth() * 0.62f), 3.0f);
        }
        else
        {
            Path tri;
            tri.addTriangle (icon.getX() + 4.0f, icon.getY(), icon.getRight(), icon.getCentreY(), icon.getX() + 4.0f, icon.getBottom());
            g.fillPath (tri);
        }

        // delete
        auto del = r.removeFromRight ((float) deleteW);
        g.setColour (Theme::divider);
        g.fillRect (del.withWidth (1.0f).reduced (0.0f, 16.0f));
        Icons::draw (g, Icons::get (Icons::close), del.withSizeKeepingCentre (26.0f, 26.0f), overDelete && isMouseButtonDown() ? Theme::danger : Theme::dim, 2.4f);

        // name and what the loop is
        r.removeFromLeft (4.0f);
        drawFittedLine (g, loopName (info.file), r.removeFromTop (r.getHeight() * 0.56f).withTrimmedTop (8.0f), Justification::bottomLeft,
                        Theme::font (21.0f, true), Theme::text);

        String sub;
        if (info.bars > 0)
            sub << info.bars << (info.bars == 1 ? " bar" : " bars") << "  \xc2\xb7  " << info.beatsPerBar << "/4  \xc2\xb7  ";
        if (info.bpm > 0.0)
            sub << String (info.bpm, std::abs (info.bpm - std::round (info.bpm)) < 0.05 ? 0 : 1) << " BPM  \xc2\xb7  ";
        sub << mmss (info.seconds) << "  \xc2\xb7  " << info.saved.formatted ("%d %b %Y %H:%M");
        drawFittedLine (g, String (CharPointer_UTF8 (sub.toRawUTF8())), r.withTrimmedBottom (8.0f), Justification::topLeft,
                        Theme::font (15.0f), Theme::dim);
    }

    void mouseDown (const MouseEvent& e) override
    {
        overDelete = e.x > getWidth() - deleteW;
        repaint();
    }

    void mouseUp (const MouseEvent& e) override
    {
        repaint();
        if (! e.mouseWasClicked())
            return;   // a swipe scrolled the list
        if (overDelete) { if (onDelete) onDelete(); }
        else if (onPlay) onPlay();
    }

    const Looper::LoopInfo info;

private:
    bool overDelete = false;
};

//==============================================================================
LoopLibraryPanel::LoopLibraryPanel()
{
    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (view);

    tempoButton.setToggleState ((bool) AppSettings::get().getValue ("jamTakesTempo", true), dontSendNotification);
    tempoButton.onClick = [this] { AppSettings::get().setValue ("jamTakesTempo", tempoButton.getToggleState()); };
    stopButton.onClick = [this]
    {
        auto& looper = Looper::get();
        if (looper.getState() == Looper::State::playing || looper.getState() == Looper::State::overdubbing || looper.getWaiting() != 0)
            looper.pressStop();
    };
    folderButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Folder for loops", Looper::getFolder());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [safe = SafePointer<LoopLibraryPanel> (this)] (const FileChooser& fc)
        {
            if (safe == nullptr || fc.getResult() == File())
                return;
            Looper::setFolder (fc.getResult());
            safe->refresh();
        });
    };

    for (auto* b : { &tempoButton, &stopButton, &folderButton })
    {
        b->setFontSize (15.0f);
        addAndMakeVisible (b);
    }
}

LoopLibraryPanel::~LoopLibraryPanel()
{
    stopTimer();
}

void LoopLibraryPanel::visibilityChanged()
{
    if (isVisible())
        startTimerHz (8);
    else
        stopTimer();
}

void LoopLibraryPanel::refresh()
{
    loops = Looper::listLoops();
    rows.clear();

    for (auto& info : loops)
    {
        auto* row = rows.add (new Row (info));
        const auto file = info.file;
        row->onPlay = [this, file] { play (file); };
        row->onDelete = [this, file]
        {
            auto doDelete = [safe = SafePointer<LoopLibraryPanel> (this), file]
            {
                file.moveToTrash() || file.deleteFile();
                if (safe != nullptr)
                    safe->refresh();
            };
            if (onConfirm)
                onConfirm ("Delete loop", "Delete \"" + loopName (file) + "\"?", "DELETE", doDelete);
            else
                doDelete();
        };
        holder.addAndMakeVisible (row);
    }

    layoutRows();
    timerCallback();
    repaint();
}

void LoopLibraryPanel::play (const File& file)
{
    const auto error = Looper::get().jam (file, tempoButton.getToggleState());
    if (error.isNotEmpty())
    {
        if (onMessage) onMessage (error);
        return;
    }

    playingFile = file;
    const auto info = Looper::describe (file);
    if (onMessage)
        onMessage ("Jamming to " + loopName (file)
                   + (info.bpm > 0.0 && tempoButton.getToggleState() ? " at " + String (info.bpm, 0) + " BPM" : String())
                   + (Looper::get().isSyncedToClick() ? " - it starts on the next bar" : String()));
    timerCallback();
}

void LoopLibraryPanel::timerCallback()
{
    auto& looper = Looper::get();
    const auto s = looper.getState();
    const bool active = s == Looper::State::playing || s == Looper::State::overdubbing || looper.getWaiting() != 0;

    if (! looper.hasLoop())
        playingFile = File();

    for (auto* r : rows)
    {
        const bool on = active && r->info.file == playingFile;
        if (r->playing != on)
        {
            r->playing = on;
            r->repaint();
        }
    }

    stopButton.setEnabled (active);

    String text;
    if (looper.getWaiting() != 0)
        text = "Starts in " + String (looper.getBeatsToStart()) + " beats";
    else if (active)
        text = "Playing " + (playingFile != File() ? loopName (playingFile) + "  " : String())
             + mmss (looper.getPositionSeconds()) + " / " + mmss (looper.getLengthSeconds()) + "  -  overdub with REC";
    else
        text = String ((int) loops.size()) + (loops.size() == 1 ? " loop" : " loops") + " in " + Looper::getFolder().getFullPathName();

    if (text != nowText)
    {
        nowText = text;
        repaint (infoArea);
    }
}

void LoopLibraryPanel::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (52);
    folderButton.setBounds (top.removeFromRight (170).withSizeKeepingCentre (170, 48));
    top.removeFromRight (10);
    stopButton.setBounds (top.removeFromRight (110).withSizeKeepingCentre (110, 48));
    top.removeFromRight (10);
    tempoButton.setBounds (top.removeFromRight (260).withSizeKeepingCentre (260, 48));
    infoArea = top;
    r.removeFromTop (10);
    view.setBounds (r);
    layoutRows();
}

void LoopLibraryPanel::layoutRows()
{
    const int w = jmax (100, view.getWidth() - 18);
    int y = 0;
    for (auto* row : rows)
    {
        row->setBounds (0, y, w, rowH);
        y += rowH + gap;
    }
    holder.setSize (w, jmax (y, 10));
}

void LoopLibraryPanel::paint (Graphics& g)
{
    drawFittedLine (g, nowText, infoArea.toFloat(), Justification::centredLeft, Theme::font (17.0f, true), Theme::text2);

    if (rows.isEmpty())
        drawFittedLine (g, "No saved loops yet - record one in the looper and press SAVE LOOP (or put WAV files in the loop folder).",
                        view.getBounds().toFloat().removeFromTop (60.0f), Justification::centredLeft, Theme::font (17.0f), Theme::dim);
}
