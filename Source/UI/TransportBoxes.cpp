#include "UI/TransportBoxes.h"
#include "Audio/Looper.h"
#include "Audio/Metronome.h"
#include "Audio/Recorder.h"
#include "Audio/Tempo.h"
#include "Settings/AppSettings.h"

namespace
{
    String bpmText (double bpm)
    {
        return String (bpm, bpm == std::round (bpm) ? 0 : 1);
    }

    String mmss (double s)
    {
        const int t = (int) s;
        return String (t / 60) + ":" + String (t % 60).paddedLeft ('0', 2);
    }

    void label (Graphics& g, const String& text, Rectangle<int> r)
    {
        drawFittedLine (g, text, r.toFloat(), Justification::centredLeft, Theme::font (15.0f, true).withExtraKerningFactor (0.08f), Theme::dim);
    }
}

//==============================================================================
void LevelBar::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    g.setColour (Theme::control);
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (Theme::outline);
    g.drawRoundedRectangle (r, 12.0f, 1.0f);

    auto fill = r.reduced (4.0f);
    g.setColour (Theme::accent.withAlpha (0.85f));
    g.fillRoundedRectangle (fill.withWidth (jmax (fill.getHeight(), fill.getWidth() * value)), 9.0f);

    if (textFor)
        drawFittedLine (g, textFor (value), r.reduced (14.0f, 0.0f), Justification::centredRight, Theme::font (16.0f, true), Theme::text);
}

void LevelBar::mouseDrag (const MouseEvent& e)
{
    setValue ((float) (e.position.x - 5.0f) / (float) jmax (1, getWidth() - 10));
    if (onChange)
        onChange (value);
}

//==============================================================================
MetronomeBox::MetronomeBox (ChainEngine& e) : engine (e)
{
    auto& m = Metronome::get();

    startButton.setFontSize (19.0f);
    startButton.onClick = [this] { Metronome::get().setRunning (startButton.getToggleState()); refresh(); };
    addAndMakeVisible (startButton);

    tapButton.setFontSize (19.0f);
    tapButton.onClick = [this] { Tempo::get().tap(); changed(); refresh(); };
    addAndMakeVisible (tapButton);

    for (auto delta : { -5, -1, 1, 5 })
    {
        auto* b = nudges.add (new BarButton ((delta > 0 ? "+" : String (CharPointer_UTF8 ("\xe2\x88\x92"))) + String (std::abs (delta))));
        b->setFontSize (18.0f);
        b->onClick = [this, delta] { nudge (delta); };
        addAndMakeVisible (b);
    }

    beats.setSelected (m.getBeats() - 2);
    beats.onChange = [this] (int i) { Metronome::get().setBeats (i + 2); changed(); };
    addAndMakeVisible (beats);

    sound.setSelected (m.getSound());
    sound.onChange = [this] (int i) { Metronome::get().setSound (i); changed(); };
    addAndMakeVisible (sound);

    accentButton.setToggleState (m.getAccent(), dontSendNotification);
    accentButton.onClick = [this] { Metronome::get().setAccent (accentButton.getToggleState()); changed(); };
    addAndMakeVisible (accentButton);

    level.setValue (m.getVolume());
    level.textFor = [] (float v) { return String (roundToInt (v * 100.0f)) + " %"; };
    level.onChange = [this] (float v) { Metronome::get().setVolume (v); changed(); };
    addAndMakeVisible (level);

    output.setSelected (m.getOutputPair());
    output.onChange = [this] (int i) { engine.setClickOutput (i); repaint(); };
    addAndMakeVisible (output);

    inPresetButton.setToggleState (engine.isMetronomeInPreset(), dontSendNotification);
    inPresetButton.onClick = [this]
    {
        engine.setMetronomeInPreset (inPresetButton.getToggleState());
        if (! inPresetButton.getToggleState())
            Metronome::get().saveToSettings();
        refresh();
    };
    addAndMakeVisible (inPresetButton);

    fromPresetButton.onClick = [this] { if (engine.loadMetronomeFromPreset()) refresh(); };
    addAndMakeVisible (fromPresetButton);

    for (auto* s : { &beats, &sound, &output })
        s->setFontSize (16.0f);
    for (auto* b : { &accentButton, &inPresetButton, &fromPresetButton })
        b->setFontSize (16.0f);

    setSize (600, 524);
    refresh();
    startTimerHz (12);
}

void MetronomeBox::nudge (double delta)
{
    Tempo::get().setBpm (std::round (Tempo::get().getBpm()) + delta);
    changed();
    refresh();
}

void MetronomeBox::changed()
{
    // a preset that stores the metronome gets edited; otherwise the global settings change
    if (engine.isMetronomeInPreset())
        engine.markDirty();
    else
        Metronome::get().saveToSettings();
}

void MetronomeBox::refresh()
{
    auto& m = Metronome::get();
    startButton.setToggleState (m.isRunning(), dontSendNotification);
    startButton.setButtonText (m.isRunning() ? "STOP" : "START");
    beats.setSelected (m.getBeats() - 2);
    sound.setSelected (m.getSound());
    accentButton.setToggleState (m.getAccent(), dontSendNotification);
    level.setValue (m.getVolume());
    inPresetButton.setToggleState (engine.isMetronomeInPreset(), dontSendNotification);
    fromPresetButton.setEnabled (engine.isMetronomeInPreset());

    const bool midi = Tempo::get().isFromMidiClock();
    for (auto* b : nudges)
        b->setEnabled (! midi);
    tapButton.setEnabled (! midi);
    repaint();
}

void MetronomeBox::timerCallback()
{
    const auto t = bpmText (Tempo::get().getBpm()) + (Tempo::get().isFromMidiClock() ? "m" : "")
                 + String (Metronome::get().getLastBeatMs()) + (Metronome::get().isRunning() ? "r" : "");
    if (t != lastBpmText)
    {
        lastBpmText = t;
        refresh();
    }
}

void MetronomeBox::resized()
{
    auto r = getLocalBounds().reduced (22, 18);
    const int rowH = 52, gap = 12;

    auto top = r.removeFromTop (84);
    startButton.setBounds (top.removeFromLeft (140));
    tapButton.setBounds (top.removeFromRight (120));
    bpmArea = top.reduced (10, 0);
    r.removeFromTop (gap);

    auto row = r.removeFromTop (rowH);
    const int w = (row.getWidth() - 3 * 10) / 4;
    for (auto* b : nudges)
    {
        b->setBounds (row.removeFromLeft (w));
        row.removeFromLeft (10);
    }
    r.removeFromTop (gap);

    auto line = [&] (int index) { auto l = r.removeFromTop (rowH); labelArea[index] = l.removeFromLeft (96); r.removeFromTop (gap); return l; };

    beats.setBounds (line (0));
    auto soundRow = line (1);
    accentButton.setBounds (soundRow.removeFromRight (130));
    soundRow.removeFromRight (10);
    sound.setBounds (soundRow);
    level.setBounds (line (2));
    output.setBounds (line (3));

    auto bottom = r.removeFromTop (rowH);
    inPresetButton.setBounds (bottom.removeFromLeft (bottom.getWidth() / 2 - 5));
    bottom.removeFromLeft (10);
    fromPresetButton.setBounds (bottom);
}

void MetronomeBox::paint (Graphics& g)
{
    const bool midi = Tempo::get().isFromMidiClock();
    auto b = bpmArea.toFloat();
    drawFittedLine (g, bpmText (Tempo::get().getBpm()), b.removeFromTop (46.0f), Justification::centred, Theme::font (44.0f, true), Theme::text);
    drawFittedLine (g, midi ? "BPM  (MIDI CLOCK)" : "BPM", b.removeFromTop (20.0f), Justification::centred, Theme::font (14.0f, true).withExtraKerningFactor (0.1f),
                    midi ? Theme::warn : Theme::dim);

    // beat lights: one per beat of the bar, the current one lit
    auto& m = Metronome::get();
    const int n = m.getBeats();
    const bool fresh = m.isRunning() && Time::getMillisecondCounter() - m.getLastBeatMs() < 140;
    const float d = 9.0f, step = 16.0f;
    float x = bpmArea.toFloat().getCentreX() - (n - 1) * step * 0.5f;
    const float y = (float) bpmArea.getBottom() - d - 2.0f;
    for (int i = 0; i < n; ++i, x += step)
    {
        const bool on = fresh && m.getLastBeatInBar() == i;
        g.setColour (on ? (i == 0 && m.getAccent() ? Theme::led : Theme::accent) : Theme::ledOff);
        g.fillEllipse (x - d * 0.5f, y, d, d);
    }

    label (g, "BEATS", labelArea[0]);
    label (g, "SOUND", labelArea[1]);
    label (g, "LEVEL", labelArea[2]);
    label (g, "OUTPUT", labelArea[3]);

    if (m.getOutputPair() > 0 && ! m.isRoutedSeparately())
    {
        auto note = output.getBounds().toFloat().translated (0.0f, (float) output.getHeight() - 2.0f).withHeight (14.0f);
        drawFittedLine (g, "not available on this interface: the click plays on the main output", note, Justification::centredLeft,
                        Theme::font (12.5f, true), Theme::warn);
    }
}

//==============================================================================
LooperBox::LooperBox()
{
    auto& looper = Looper::get();

    for (auto* b : { &mainButton, &stopButton, &undoButton, &redoButton, &clearButton })
    {
        b->setFontSize (19.0f);
        addAndMakeVisible (*b);
    }
    mainButton.onClick  = [this] { Looper::get().pressMain(); refresh(); };
    stopButton.onClick  = [this] { Looper::get().pressStop(); refresh(); };
    undoButton.onClick  = [this] { Looper::get().undo(); refresh(); };
    redoButton.onClick  = [this] { Looper::get().redo(); refresh(); };
    clearButton.onClick = [this] { Looper::get().clear(); refresh(); };

    // loop level: -60 ... +6 dB
    level.setValue ((looper.getLevelDb() + 60.0f) / 66.0f);
    level.textFor = [] (float v) { const float db = v * 66.0f - 60.0f; return v <= 0.0f ? String ("off") : String (db, 1) + " dB"; };
    level.onChange = [] (float v) { Looper::get().setLevelDb (v * 66.0f - 60.0f); };
    addAndMakeVisible (level);

    lockButton.setToggleState (looper.isLockedToTempo(), dontSendNotification);
    lockButton.onClick = [this]
    {
        Looper::get().setLockedToTempo (lockButton.getToggleState());
        AppSettings::get().setValue ("loopLock", lockButton.getToggleState());
    };

    // REC / PLAY wait for the click's next bar line (REC with the click off starts it and counts in one bar)
    syncButton.setToggleState (looper.isSyncedToClick(), dontSendNotification);
    syncButton.onClick = [this]
    {
        Looper::get().setSyncedToClick (syncButton.getToggleState());
        AppSettings::get().setValue ("loopSync", syncButton.getToggleState());
        refresh();
    };

    // longest loop: more memory for longer loops (reallocates at once; a loop that is there is kept)
    {
        const double secs = looper.getMaxSeconds();
        maxLength.setSelected (secs >= 300.0 ? 2 : (secs >= 180.0 ? 1 : 0));
    }
    maxLength.setFontSize (15.0f);
    maxLength.onChange = [this] (int i)
    {
        const double secs = i == 2 ? 300.0 : (i == 1 ? 180.0 : 90.0);
        Looper::get().setMaxSeconds (secs);
        AppSettings::get().setValue ("loopMaxSeconds", secs);
        refresh();
    };
    addAndMakeVisible (maxLength);

    // loop join: how long the end of the loop crossfades into its start
    static constexpr int joinSteps[] { 4, 10, 25, 50 };
    {
        int sel = 0;
        for (int i = 0; i < 4; ++i)
            if (looper.getJoinMs() >= joinSteps[i])
                sel = i;
        joinLength.setSelected (sel);
    }
    joinLength.setFontSize (15.0f);
    joinLength.onChange = [] (int i)
    {
        Looper::get().setJoinMs (joinSteps[jlimit (0, 3, i)]);
        AppSettings::get().setValue ("loopJoinMs", joinSteps[jlimit (0, 3, i)]);
    };
    addAndMakeVisible (joinLength);

    // end trim (free loops): moves where the loop ends - negative if you tend to hit the switch late
    static constexpr int trimSteps[] { -40, -20, -10, 0, 10, 20 };
    {
        int sel = 3;
        for (int i = 0; i < 6; ++i)
            if (looper.getEndTrimMs() == trimSteps[i])
                sel = i;
        endTrim.setSelected (sel);
    }
    endTrim.setFontSize (15.0f);
    endTrim.onChange = [] (int i)
    {
        Looper::get().setEndTrimMs (trimSteps[jlimit (0, 5, i)]);
        AppSettings::get().setValue ("loopEndTrimMs", trimSteps[jlimit (0, 5, i)]);
    };
    addAndMakeVisible (endTrim);

    for (auto* b : { &saveButton, &loadButton, &loopFolderButton, &recordButton, &recFolderButton, &lockButton, &syncButton })
    {
        b->setFontSize (16.0f);
        addAndMakeVisible (*b);
    }

    saveButton.onClick = [this] { if (onSaveLoop) onSaveLoop(); Timer::callAfterDelay (300, [safe = SafePointer<LooperBox> (this)] { if (safe != nullptr) safe->rebuildLibrary(); }); };

    // every saved loop, as a touch list to jam to (the call-out closes so the list gets the screen)
    loadButton.onClick = [this]
    {
        auto show = onShowLibrary;
        if (auto* box = findParentComponentOfClass<CallOutBox>())
            box->dismiss();
        if (show)
            MessageManager::callAsync (show);
    };

    loopFolderButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Folder for loops", Looper::getFolder());
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [safe = SafePointer<LooperBox> (this)] (const FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().isDirectory())
            {
                Looper::setFolder (fc.getResult());
                safe->rebuildLibrary();
            }
        });
    };

    recordButton.onClick = [this] { if (onToggleRecording) onToggleRecording(); refresh(); };
    recFolderButton.onClick = []
    {
        auto f = Recorder::getFolder();
        f.createDirectory();
        f.startAsProcess();
    };

    setSize (640, 722);
    rebuildLibrary();
    refresh();
    startTimerHz (10);
}

void LooperBox::rebuildLibrary()
{
    library.clear();
    for (auto& f : Looper::savedLoops (6))
    {
        auto* b = library.add (new BarButton (f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("Loop ", false, false).isNotEmpty()
                                                  ? f.getFileNameWithoutExtension().fromFirstOccurrenceOf ("Loop ", false, false)
                                                  : f.getFileNameWithoutExtension()));
        b->setFontSize (14.0f);
        b->onClick = [this, f]
        {
            // jam: load, take its tempo (setting of the loop list), play
            const auto error = Looper::get().jam (f, (bool) AppSettings::get().getValue ("jamTakesTempo", true));
            if (onMessage)
                onMessage (error.isNotEmpty() ? error : "Jamming to " + f.getFileNameWithoutExtension());
            refresh();
        };
        addAndMakeVisible (b);
    }
    resized();
}

void LooperBox::refresh()
{
    const auto& looper = Looper::get();
    const auto s = looper.getState();
    endTrim.setEnabled (! looper.isLockedToTempo() && ! looper.isSyncedToClick());   // whole bars need no trim

    static const char* mainText[] = { "REC", "PLAY", "OVERDUB", "PLAY", "PLAY" };
    mainButton.setButtonText (mainText[(int) s]);
    mainButton.setFilled (s == Looper::State::recording || s == Looper::State::overdubbing);
    stopButton.setButtonText (s == Looper::State::stopped ? "PLAY" : "STOP");
    stopButton.setEnabled (s != Looper::State::empty);
    undoButton.setEnabled (looper.canUndo());
    undoButton.setButtonText (looper.getUndoCount() > 1 ? "UNDO " + String (looper.getUndoCount()) : String ("UNDO"));
    redoButton.setEnabled (looper.canRedo());
    clearButton.setEnabled (s != Looper::State::empty);
    saveButton.setEnabled (looper.hasLoop());

    switch (s)
    {
        case Looper::State::empty:       statusText = looper.isSyncedToClick() ? "Empty - REC starts a loop on the next bar of the click"
                                                                               : "Empty - REC starts a loop, press again to close it"; break;
        case Looper::State::recording:   statusText = "Recording  " + mmss (looper.getRecordedSeconds()) + "  (max " + mmss (looper.getMaxSeconds()) + ")"; break;
        case Looper::State::playing:     statusText = "Playing  " + mmss (looper.getPositionSeconds()) + " / " + mmss (looper.getLengthSeconds())
                                                      + (looper.getBars() > 0 ? "  (" + String (looper.getBars()) + (looper.getBars() == 1 ? " bar)" : " bars)") : String()); break;
        case Looper::State::overdubbing: statusText = "Overdubbing  " + mmss (looper.getPositionSeconds()) + " / " + mmss (looper.getLengthSeconds()); break;
        case Looper::State::stopped:     statusText = "Stopped  (" + mmss (looper.getLengthSeconds()) + " loop)"; break;
    }

    // sync to click: waiting for the bar line
    if (const int w = looper.getWaiting(); w != 0)
    {
        const int beats = looper.getBeatsToStart();
        statusText = String (w == 1 ? "Count-in - recording starts" : "Waiting for the bar - plays")
                   + (beats > 0 ? " in " + String (beats) + (beats == 1 ? " beat" : " beats") : String (" on the next bar"))
                   + "  (press again to cancel)";
        mainButton.setButtonText ("CANCEL");
        mainButton.setFilled (false);
        stopButton.setButtonText ("CANCEL");
        stopButton.setEnabled (true);
    }

    lockButton.setEnabled (! looper.isSyncedToClick());   // sync already makes whole-bar loops

    const bool rec = Recorder::get().isRecording();
    recordButton.setToggleState (rec, dontSendNotification);
    recordButton.setButtonText (rec ? "STOP RECORDING" : "RECORD OUTPUT");
    recordText = rec ? "Recording " + mmss (Recorder::get().getSeconds()) + " to " + Recorder::get().getFile().getFileName()
                     : "Saves what you hear (without the click) to " + Recorder::getFolder().getFullPathName();
    repaint();
}

void LooperBox::timerCallback()
{
    refresh();
}

void LooperBox::resized()
{
    auto r = getLocalBounds().reduced (22, 18);
    statusArea = r.removeFromTop (34);
    r.removeFromTop (8);

    auto row = r.removeFromTop (64);
    mainButton.setBounds (row.removeFromLeft (170));
    row.removeFromLeft (10);
    stopButton.setBounds (row.removeFromLeft (110));
    row.removeFromLeft (10);
    const int w = (row.getWidth() - 20) / 3;
    undoButton.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (10);
    redoButton.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (10);
    clearButton.setBounds (row);
    r.removeFromTop (14);

    auto lv = r.removeFromTop (50);
    levelLabel = lv.removeFromLeft (96);
    level.setBounds (lv);
    r.removeFromTop (14);

    auto lockRow = r.removeFromTop (44);
    lockButton.setBounds (lockRow.removeFromLeft (220));
    lockRow.removeFromLeft (10);
    syncButton.setBounds (lockRow.removeFromLeft (220));
    r.removeFromTop (10);

    auto maxRow = r.removeFromTop (44);
    maxLabel = maxRow.removeFromLeft (150);
    maxLength.setBounds (maxRow.removeFromLeft (300));
    r.removeFromTop (10);

    auto joinRow = r.removeFromTop (44);
    joinLabel = joinRow.removeFromLeft (150);
    joinLength.setBounds (joinRow.removeFromLeft (360));
    r.removeFromTop (10);

    auto trimRow = r.removeFromTop (44);
    trimLabel = trimRow.removeFromLeft (150);
    endTrim.setBounds (trimRow);
    r.removeFromTop (12);

    auto files = r.removeFromTop (52);
    const int fw = (files.getWidth() - 20) / 3;
    saveButton.setBounds (files.removeFromLeft (fw));
    files.removeFromLeft (10);
    loadButton.setBounds (files.removeFromLeft (fw));
    files.removeFromLeft (10);
    loopFolderButton.setBounds (files);
    r.removeFromTop (8);

    // the latest saved loops, tap to load
    libraryLabel = r.removeFromTop (library.isEmpty() ? 0 : 24);
    if (! library.isEmpty())
    {
        auto lib = r.removeFromTop (92);
        const int lw = (lib.getWidth() - 20) / 3;
        for (int i = 0; i < library.size(); ++i)
            library[i]->setBounds (lib.getX() + (i % 3) * (lw + 10), lib.getY() + (i / 3) * 48, lw, 42);
    }
    r.removeFromTop (14);

    auto rec = r.removeFromTop (52);
    recordButton.setBounds (rec.removeFromLeft (rec.getWidth() / 2 + 60));
    rec.removeFromLeft (10);
    recFolderButton.setBounds (rec);
    recordArea = r.removeFromTop (34);
}

void LooperBox::paint (Graphics& g)
{
    drawFittedLine (g, statusText, statusArea.toFloat(), Justification::centredLeft, Theme::font (20.0f, true), Theme::text);
    label (g, "LOOP LEVEL", levelLabel);
    label (g, "LONGEST LOOP", maxLabel);
    label (g, "LOOP JOIN", joinLabel);
    label (g, Looper::get().isLockedToTempo() || Looper::get().isSyncedToClick() ? "END TRIM (OFF: BARS)" : "END TRIM (MS)", trimLabel);
    if (! library.isEmpty())
        label (g, "LATEST LOOPS - TAP TO JAM", libraryLabel);
    drawFittedLine (g, recordText, recordArea.toFloat(), Justification::centredLeft, Theme::font (14.0f, true), Theme::dim);

    // loop progress line under the status
    const auto& looper = Looper::get();
    if (looper.hasLoop() && looper.getLengthSeconds() > 0.0)
    {
        auto bar = statusArea.toFloat().removeFromBottom (3.0f);
        g.setColour (Theme::track);
        g.fillRect (bar);
        g.setColour (looper.getState() == Looper::State::overdubbing ? Theme::led : Theme::accent);
        g.fillRect (bar.withWidth (bar.getWidth() * (float) (looper.getPositionSeconds() / looper.getLengthSeconds())));
    }
}
