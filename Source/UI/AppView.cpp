#include "UI/AppView.h"
#include "UI/TouchMenu.h"
#include "UI/Overlay.h"
#include "Audio/Looper.h"
#include "Audio/Recorder.h"
#include "Native/NativeBlocks.h"
#include "Settings/AppSettings.h"

namespace
{
    const String dot = String (CharPointer_UTF8 (" \xc2\xb7 "));

    /** Small panel of knobs shown in a call-out (lane mix, master). */
    class KnobBox final : public Component, private Timer
    {
    public:
        void add (std::unique_ptr<KnobComponent> k)   { addAndMakeVisible (*k); knobs.push_back (std::move (k)); }
        void addButton (std::unique_ptr<BarButton> b) { addAndMakeVisible (*b); buttons.push_back (std::move (b)); }

        void start()
        {
            setSize (40 + 200 * (int) knobs.size() + 140 * (int) buttons.size(), 110);
            startTimerHz (10);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (20, 16);
            for (auto& k : knobs)
                k->setBounds (r.removeFromLeft (200).reduced (4, 0));
            for (auto& b : buttons)
                b->setBounds (r.removeFromLeft (140).withSizeKeepingCentre (130, 54));
        }

    private:
        void timerCallback() override { for (auto& k : knobs) k->refresh(); }
        std::vector<std::unique_ptr<KnobComponent>> knobs;
        std::vector<std::unique_ptr<BarButton>> buttons;
    };

    std::unique_ptr<KnobComponent> dbKnob (const String& name, double min, double max, std::function<double()> get,
                                           std::function<void (double)> set)
    {
        KnobComponent::Config c;
        c.name = name;
        c.min = min; c.max = max; c.defaultValue = 0.0; c.interval = 0.1;
        c.get = std::move (get);
        c.set = set;
        c.commit = set;
        c.textFor = [] (double v) { return (v > 0.0 ? "+" : "") + String (v, 1) + " dB"; };
        c.labelRight = true;
        c.labelSize = 14.0f;
        c.valueSize = 22.0f;
        return std::make_unique<KnobComponent> (c);
    }
}

static std::unique_ptr<KnobComponent> panKnob (const String& name, std::function<double()> get, std::function<void (double)> set)
{
    KnobComponent::Config c;
    c.name = name;
    c.min = -1.0; c.max = 1.0; c.defaultValue = 0.0; c.interval = 0.01;
    c.get = std::move (get);
    c.set = set;
    c.commit = set;
    c.textFor = [] (double v)
    {
        const int pct = roundToInt (std::abs (v) * 100.0);
        return pct == 0 ? String ("Centre") : (v < 0.0 ? "L " : "R ") + String (pct);
    };
    c.labelRight = true;
    c.labelSize = 14.0f;
    c.valueSize = 22.0f;
    return std::make_unique<KnobComponent> (c);
}

/** The name of the mode that was just switched to, across the whole screen in the strip's colour:
    0.5 s fade in, 1 s fully visible, 0.5 s fade out. Lets clicks through. */
struct AppView::ModeFlash final : public Component, private Timer
{
    ModeFlash() { setInterceptsMouseClicks (false, false); }

    void start (const String& t, Colour c)
    {
        text = t; colour = c; startMs = Time::getMillisecondCounter();
        setVisible (true);
        toFront (false);
        startTimerHz (60);
        repaint();
    }

    float alpha() const
    {
        const float ms = (float) (Time::getMillisecondCounter() - startMs);
        if (ms < 500.0f)  return ms / 500.0f;
        if (ms < 1500.0f) return 1.0f;
        return jmax (0.0f, 1.0f - (ms - 1500.0f) / 500.0f);
    }

    void timerCallback() override
    {
        if (Time::getMillisecondCounter() - startMs >= 2000)
        {
            stopTimer();
            setVisible (false);
            return;
        }
        repaint();
    }

    void paint (Graphics& g) override
    {
        const float a = alpha();
        g.setColour (Colours::black.withAlpha (0.55f * a));
        g.fillAll();
        const auto f = Theme::font (150.0f, true).withExtraKerningFactor (0.1f);
        g.setColour (colour.withAlpha (a));
        g.setFont (f);
        g.drawFittedText (text, getLocalBounds().reduced (20), Justification::centred, 1, 0.5f);
    }

    String text;
    Colour colour;
    uint32 startMs = 0;
};

AppView::AppView (ChainEngine& e, ModuleCatalog& cat, PluginScanner& scanner, KnownPluginList& known,
                  AudioDeviceManager& dm, FootController& f, PresetLibrary& lib)
    : engine (e), catalog (cat), foot (f), library (lib),
      header (e), grid (e), gear (e), footer (e, f),
      editor (e), picker (e, cat), stage (e, f), pluginPresetsPanel (cat),
      pluginsPanel (known, scanner, cat), paramsPanel (e), midiPanel (f, e), audioPanel (dm, e), gatePanel (e)
{
    setComponentID ("appview");
    addAndMakeVisible (header);
    addAndMakeVisible (grid);
    addChildComponent (gear);

    pinch.onPinch = [this] (bool spread)
    {
        if (spread != gear.isVisible())
        {
            setGearView (spread);
            showMessage (spread ? "Gear view (pinch to go back to the grid)" : "Grid", 1500);
        }
    };
    grid.addMouseListener (&pinch, true);
    gear.addMouseListener (&pinch, true);
    addAndMakeVisible (footer);

    viewToggle.setFontSize (17.0f);
    viewToggle.onChange = [this] (int i)
    {
        if (i == 2)
        {
            viewToggle.setSelected (gear.isVisible() ? 1 : 0);
            toggleStageView();
            return;
        }
        setGearView (i == 1);
    };
    addAndMakeVisible (viewToggle);

    compareButton.setFontSize (15.0f);
    compareButton.setClickingTogglesState (false);
    compareButton.onClick = [this] { if (onCompare) onCompare(); };
    addChildComponent (compareButton);

    pathTabs.setFontSize (17.0f);
    pathTabs.onChange = [this] (int i) { grid.setPath (i); gear.setPath (i); };
    addChildComponent (pathTabs);

    addInput2.setDashed (true);
    addInput2.setIcon (Icons::plus);
    addInput2.setTextColour (Theme::dim2);
    addInput2.onClick = [this]
    {
        engine.setPath2Enabled (true);
        pathTabs.setSelected (1, sendNotificationSync);
        showMessage ("INPUT 2: a second chain from your interface's second input, mixed into the output. "
                     "Remove it in the menu.", 7000);
    };
    addAndMakeVisible (addInput2);

    // --- header / footer
    header.onMenu = [this] { if (onMenu) onMenu(); };
    header.onPrevious = [this] { if (onPrevPreset) onPrevPreset(); };
    header.onNext = [this] { if (onNextPreset) onNextPreset(); };
    header.onPresetName = [this] { toggleDrawer (presetsDrawer); };

    header.onMaster = [this] { showMasterBox(); };
    header.onCpu = [this] { showCpuBox(); };
    header.onMetronome = [this] { showMetronomeBox(); };

    modeFlash = std::make_unique<ModeFlash>();
    addChildComponent (*modeFlash);
    footer.onModeChanged = [this] (int mode)
    {
        if (! tuner.isVisible())
            modeFlash->start (ModeStrips::names()[mode], ModeStrips::colourFor (mode));
    };

    menuBackdrop.onClick = [this] { closeMenuPanel(); };
    addChildComponent (menuBackdrop);

    // --- grid / gear
    grid.onOpenBlock = [this] (SlotProcessor* s) { openEditor (s); };
    grid.onAddBlock = [this] (CellPos p) { showPicker (p, nullptr); };
    grid.onBlockMenu = [this] (SlotProcessor* s) { showBlockMenu (s); };
    grid.onMixMenu = [this] (int path) { showMixBox (path); };
    grid.onRemoveLane = [this] (int path)
    {
        int count = 0;
        for (int c = 0; c < ChainEngine::numCols; ++c)
            if (engine.getAt ({ path, 1, c }) != nullptr)
                ++count;

        confirm ("Remove the parallel lane?",
                 String (count) + (count == 1 ? " block" : " blocks") + " in the parallel lane and their scene settings, "
                 "stomp switches and expression mappings are removed from this preset.",
                 "REMOVE", true, [safe = SafePointer<AppView> (this), path]
        {
            if (safe == nullptr)
                return;
            for (int c = 0; c < ChainEngine::numCols; ++c)
                if (auto* s = safe->engine.getAt ({ path, 1, c }))
                    safe->engine.removeModule (s);
        });
    };
    grid.onError = [this] (const String& m) { showMessage (m, 4000); };

    gear.onOpenBlock = [this] (SlotProcessor* s) { openEditor (s); };
    gear.onBlockMenu = [this] (SlotProcessor* s) { showBlockMenu (s); };
    gear.onAddBlock = [this] (CellPos p) { showPicker (p, nullptr); };

    // --- overlays
    editor.onClose = [this] { editor.setVisible (false); editor.setSlot (nullptr); grid.setHighlighted (nullptr); };
    editor.onSwap = [this] (SlotProcessor* s) { if (auto pos = engine.positionOf (s)) showPicker (*pos, s); };
    editor.onPluginWindow = [this] (SlotProcessor* s) { if (onOpenPluginWindow) onOpenPluginWindow (s); };
    editor.onChooseFile = [this] (SlotProcessor* s) { showCaptures (s); };
    picker.onNativePlaced = [this] (SlotProcessor* s) { showCaptures (s); };
    capturesPanel.onPick = [this] (const File& f)
    {
        if (captureTarget != nullptr && engine.contains (captureTarget))
            engine.setNativeFile (captureTarget, f);
        toggleDrawer (-1);
        grid.repaint();
    };
    editor.onAllParameters = [this] (SlotProcessor* s) { paramsPanel.setSlot (s); toggleDrawer (paramsDrawer); };
    editor.onStompMenu = [this] (SlotProcessor* s) { showStompMenu (s); };
    addChildComponent (editor);

    picker.onClose = [this] { picker.setVisible (false); };
    addChildComponent (picker);

    tuner.onClose = [this] { toggleTuner(); };

    stage.getLocation = [this]
    {
        // SETLIST mode: where you are in the set ("SONG 3 OF 12 - HYSTERIA"), read from the floor
        if (foot.getMode() == FootController::Mode::setlist && foot.setlists != nullptr && foot.setlists->getPosition() >= 0)
        {
            const int pos = foot.setlists->getPosition();
            String line = "Song " + String (pos + 1) + " of " + String (foot.setlists->getNumSongs());
            if (const auto* s = foot.setlists->getSong (pos); s != nullptr && s->name.isNotEmpty())
                line << "  -  " << s->name;
            return line;
        }
        return header.getLocation();
    };
    stage.getName = [this] { return header.getName(); };
    stage.getCpu = [this] { return header.getShownCpu(); };
    stage.getLevel = [this] { return header.getShownLevel(); };
    stage.getPath = [this] { return currentPath(); };
    stage.onClose = [this] { toggleStageView(); };
    stage.onPrevPreset = [this] { if (onPrevPreset) onPrevPreset(); };
    stage.onNextPreset = [this] { if (onNextPreset) onNextPreset(); };
    addChildComponent (stage);
    addChildComponent (tuner);

    paramsPanel.onOpenPluginWindow = [this] (SlotProcessor* s) { if (onOpenPluginWindow) onOpenPluginWindow (s); };
    paramsPanel.onChangeSource = [this] (SlotProcessor* s) { closeOverlays(); if (auto pos = engine.positionOf (s)) showPicker (*pos, s); };

    presetsPanel.getName = [this] (int i) { return library.nameOf (i); };
    presetsPanel.getCurrent = [this] { return foot.getCurrentPreset ? foot.getCurrentPreset() : 0; };
    presetsPanel.onLoad = [this] (int i) { if (onLoadPreset) onLoadPreset (i); };
    presetsPanel.onSaveHere = [this] (int i) { if (onSavePresetAt) onSavePresetAt (i); };
    presetsPanel.onDelete = [this] (int i) { if (onDeletePreset) onDeletePreset (i); };
    presetsPanel.onEditTags = [this] (int i) { if (onEditPresetTags) onEditPresetTags (i); };
    presetsPanel.onMove = [this] (int from, int to)
    {
        if (! onMovePreset || from == to)
            return;
        if (! library.exists (to))
        {
            onMovePreset (from, to);
            return;
        }
        // a preset is in the way: overwrite only after asking (it goes to the recycle bin)
        confirm ("Replace " + library.nameOf (to) + "?",
                 library.nameOf (from) + " moves to " + PresetLibrary::locationText (to) + ", replacing " + library.nameOf (to)
                     + ". " + PresetLibrary::locationText (from) + " becomes empty. The replaced preset goes to the recycle bin.",
                 "REPLACE", true, [this, from, to] { if (onMovePreset) onMovePreset (from, to); });
    };
    presetsPanel.getTags = [this] (int i) { return library.tagsOf (i); };
    presetsPanel.getAllTags = [this] { return library.allTags(); };
    presetsPanel.matches = [this] (int i, const String& text, const String& tag) { return library.matches (i, text, tag); };
    picker.getPasteName = [this] { return clipboard ? clipboard->spec.title() + " (" + clipboard->spec.sourceName() + ")" : String(); };
    picker.onPaste = [this] (CellPos c) { pasteBlock (c); };
    presetsPanel.onPluginPresets = [this] { toggleDrawer (pluginPresetsDrawer); };
    loopLibrary.onMessage = [this] (const String& m) { showMessage (m, 6000); };
    loopLibrary.onConfirm = [this] (const String& title, const String& message, const String& ok, std::function<void()> onOk)
    {
        confirm (title, message, ok, true, std::move (onOk));
    };
    pluginPresetsPanel.onPick = [this] (const PluginPresets::Entry& entry, const String& plugin)
    {
        if (onImportPluginPreset) onImportPluginPreset (entry, plugin);
    };

    backdrop.onClick = [this] { closeOverlays(); };
    addChildComponent (backdrop);
    drawer.onClose = [this] { toggleDrawer (openDrawer); };
    addChildComponent (drawer);

    foot.onToggleTuner = [this] { toggleTuner(); };
    foot.isTunerOpen = [this] { return isTunerOpen(); };
    foot.onSwitchMenu = [this] (int sw) { showSwitchMenu (sw); };
    foot.onMessage = [this] (const String& m) { showMessage (m, 8000); };
    foot.onToggleMetronome = [] { Metronome::get().toggle(); };
    foot.onSaveLoop = [this] { saveLoop(); };
    foot.onToggleRecording = [this] { toggleRecording(); };

    engine.addChangeListener (this);

    const bool gearView = (bool) AppSettings::get().getValue ("gearView", false);
    viewToggle.setSelected (gearView ? 1 : 0);
    setGearView (gearView);
    updateToolbar();

    alertBar.setAlwaysOnTop (true);
    addChildComponent (alertBar);

    setSize (designWidth, designHeight);
    startTimerHz (4);
}

AppView::~AppView()
{
    grid.removeMouseListener (&pinch);
    gear.removeMouseListener (&pinch);
    engine.removeChangeListener (this);
    foot.onToggleTuner = nullptr;
    foot.isTunerOpen = nullptr;
    foot.onSwitchMenu = nullptr;
    foot.onMessage = nullptr;
    foot.onToggleMetronome = nullptr;
    foot.onSaveLoop = nullptr;
    foot.onToggleRecording = nullptr;
}

//==============================================================================
void AppView::changeListenerCallback (ChangeBroadcaster*)
{
    updateToolbar();
    header.syncFromEngine();
    repaint (toolbarArea);
}

void AppView::updateToolbar()
{
    const bool two = engine.isPathEnabled (1);
    pathTabs.setVisible (two);
    addInput2.setVisible (! two);
    if (! two && pathTabs.getSelected() != 0)
    {
        pathTabs.setSelected (0);
        grid.setPath (0);
        gear.setPath (0);
    }
}

void AppView::AlertBar::paint (Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (Colour (0xffc62828));
    g.fillRoundedRectangle (r, 14.0f);
    auto area = r.reduced (20.0f, 4.0f);
    drawFittedLine (g, "TAP TO HIDE", area.removeFromRight (110.0f), Justification::centredRight, Theme::font (14.0f, true), Colours::white.withAlpha (0.75f));
    drawWrappedLines (g, text, area, Justification::centred, Theme::font (24.0f, true), Colours::white, 2, 28.0f);
}

void AppView::setAlert (const String& text)
{
    if (text == alertBar.text)
        return;

    alertBar.text = text;
    alertBar.setVisible (text.isNotEmpty());
    placeAlert();
    alertBar.repaint();
}

void AppView::placeAlert()
{
    // stage view and tuner: along the top edge; else over the toolbar, so the header stays in reach
    const int y = stage.isVisible() || tuner.isVisible() ? 4 : HeaderBar::height + 4;
    alertBar.setBounds (16, y, getWidth() - 32, 64);
}

void AppView::timerCallback()
{
    if (alertBar.isVisible())
        placeAlert();

    const int cmp = getCompareState ? getCompareState() : 0;
    if (cmp != lastCompareState)
    {
        lastCompareState = cmp;
        compareButton.setVisible (cmp > 0);
        compareButton.setToggleState (cmp == 3, dontSendNotification);
        compareButton.setButtonText (cmp == 3 ? "B SAVED" : (cmp == 2 ? "A EDITS" : "A/B"));
    }

    if (message.isNotEmpty() && Time::getMillisecondCounter() > messageExpiry)
    {
        message = {};
        repaint();
    }

    static bool wasLearning = false;
    if (engine.isLearning() != wasLearning)
    {
        wasLearning = engine.isLearning();
        repaint();
    }
}

void AppView::setGearView (bool g)
{
    viewToggle.setSelected (g ? 1 : 0);
    gear.setVisible (g);
    grid.setVisible (! g);
    AppSettings::get().setValue ("gearView", g);
}

void AppView::showMessage (const String& m, int ms)
{
    message = m;
    messageExpiry = Time::getMillisecondCounter() + (uint32) ms;
    repaint();
}

void AppView::setStatus (const String& s, bool warn)
{
    status = s;
    statusWarn = warn;
}

void AppView::showCaptures (SlotProcessor* s)
{
    auto* n = s != nullptr ? dynamic_cast<NativeBlock*> (s->getInner()) : nullptr;
    if (n == nullptr || ! n->usesFile())
        return;

    captureTarget = s;
    const auto use = n->getKind() != NativeBlock::Kind::nam ? CapturesPanel::Use::any
                   : (s->getSpec().role == ModuleRole::amp ? CapturesPanel::Use::amp : CapturesPanel::Use::pedal);
    capturesPanel.show (n->getKind() == NativeBlock::Kind::nam ? CapturesPanel::Kind::nam : CapturesPanel::Kind::ir, n->getFile(), use);
    if (openDrawer != capturesDrawer)
        toggleDrawer (capturesDrawer);
}

void AppView::slotAboutToBeRemoved (SlotProcessor* s)
{
    if (captureTarget == s)
        captureTarget = nullptr;

    gear.slotAboutToBeRemoved (s);
    grid.setHighlighted (nullptr);

    if (editor.getSlot() == s)
    {
        editor.setSlot (nullptr);
        editor.setVisible (false);
    }

    if (paramsPanel.getSlot() == s)
        paramsPanel.setSlot (nullptr);
}

void AppView::slotReplaced (SlotProcessor* old, SlotProcessor* now)
{
    const bool editing = editor.getSlot() == old && editor.isVisible();
    const bool params = paramsPanel.getSlot() == old;
    const bool capturing = captureTarget == old;

    slotAboutToBeRemoved (old);

    if (editing)
        openEditor (now);
    if (params)
        paramsPanel.setSlot (now);
    if (capturing)
        captureTarget = now;
}

//==============================================================================
void AppView::openEditor (SlotProcessor* s)
{
    closeOverlays();
    grid.setHighlighted (s);
    editor.setSlot (s);
    editor.setVisible (true);
    editor.toFront (false);
}

void AppView::showPicker (CellPos cell, SlotProcessor* current)
{
    picker.show (cell, current);
    picker.setVisible (true);
    picker.toFront (true);
}

void AppView::toggleStageView()
{
    const bool open = ! stage.isVisible();
    stage.setVisible (open);
    if (open)
        stage.toFront (false);
}

void AppView::toggleTuner()
{
    const bool open = ! tuner.isVisible();
    Tuner::get().setActive (open);

    if (open)
    {
        tunerMutedMaster = ! engine.getMaster().isMuted();
        engine.getMaster().setMuted (true);
        tuner.setVisible (true);
        tuner.toFront (false);
    }
    else
    {
        if (tunerMutedMaster)
            engine.getMaster().setMuted (false);
        tuner.setVisible (false);
    }
}

void AppView::toggleDrawer (int index)
{
    if (openDrawer == index || index < 0)
    {
        openDrawer = -1;
        drawer.setContent (nullptr, {});
        drawer.setVisible (false);
        backdrop.setVisible (false);
        return;
    }

    openDrawer = index;
    Component* content = nullptr;
    String title;

    switch (index)
    {
        case presetsDrawer:  content = &presetsPanel; title = "PRESETS  (32 banks of 4 - program change N loads preset N)"; break;
        case pluginsDrawer:  content = &pluginsPanel; title = "PLUGINS"; break;
        case midiDrawer:     content = &midiPanel;    title = "MIDI  /  FOOT CONTROLLER"; break;
        case audioDrawer:    content = &audioPanel;   title = "AUDIO"; break;
        case gateDrawer:     content = &gatePanel;    title = "GATE  &  TRANSPOSE"; break;
        case pluginPresetsDrawer: content = &pluginPresetsPanel; title = "PLUGIN PRESETS  (tap one to build the chain from it)"; break;
        case loopsDrawer:    content = &loopLibrary;  title = "SAVED LOOPS  (tap one to jam to it)"; break;
        case capturesDrawer:
            content = &capturesPanel;
            title = (captureTarget != nullptr && captureTarget->getSpec().role == ModuleRole::cab ? "CABINET IRs" : "NAM CAPTURES")
                  + String ("  (tap one to load it)");
            break;
        case paramsDrawer:   content = &paramsPanel;  title = paramsPanel.getSlot() != nullptr ? "ALL PARAMETERS" + dot + paramsPanel.getSlot()->getSpec().title() : String ("PARAMETERS"); break;
        default: break;
    }

    drawer.setContent (content, title);
    backdrop.setVisible (true);
    backdrop.toFront (false);
    drawer.setVisible (true);
    drawer.toFront (false);
    if (index == gateDrawer)
        gatePanel.refresh();
    if (index == presetsDrawer)
        presetsPanel.refresh();
    if (index == pluginPresetsDrawer)
        pluginPresetsPanel.refresh();
    if (index == loopsDrawer)
        loopLibrary.refresh();
    resized();
}

void AppView::showMenuPanel (std::vector<MainMenuPanel::Column> columns, std::function<void (int)> onPick, std::function<void (int)> onToggle)
{
    closeMenuPanel();
    menuPanel = std::make_unique<MainMenuPanel>();
    menuPanel->setColumns (std::move (columns));
    menuPanel->onPick = std::move (onPick);
    menuPanel->onToggle = std::move (onToggle);
    menuPanel->onClose = [safe = SafePointer<AppView> (this)] { if (safe != nullptr) safe->closeMenuPanel(); };
    addAndMakeVisible (*menuPanel);
    menuBackdrop.setVisible (true);
    menuBackdrop.toFront (false);
    menuPanel->toFront (false);
    modeFlash->toFront (false);
    resized();
}

void AppView::closeMenuPanel()
{
    menuBackdrop.setVisible (false);
    if (menuPanel == nullptr)
        return;
    menuPanel->setVisible (false);
    MessageManager::callAsync ([p = std::shared_ptr<MainMenuPanel> (std::move (menuPanel))] {});
}

void AppView::confirm (const String& title, const String& message, const String& okText, bool danger, std::function<void()> onOk)
{
    confirmBox = std::make_unique<ConfirmBox> (title, message, okText, danger, std::move (onOk));
    confirmBox->onDismiss = [safe = SafePointer<AppView> (this)]
    {
        if (safe == nullptr || safe->confirmBox == nullptr)
            return;
        safe->confirmBox->setVisible (false);
        MessageManager::callAsync ([safe] { if (safe != nullptr) safe->confirmBox.reset(); });
    };
    addAndMakeVisible (*confirmBox);
    confirmBox->setBounds (getLocalBounds());
    confirmBox->toFront (true);
}

bool AppView::closeOverlays()
{
    bool any = false;

    if (confirmBox != nullptr && confirmBox->isVisible()) { confirmBox->setVisible (false); confirmBox.reset(); return true; }
    if (menuPanel != nullptr) { closeMenuPanel(); return true; }

    if (tuner.isVisible())  { toggleTuner(); any = true; }
    if (stage.isVisible())  { toggleStageView(); any = true; }
    if (openDrawer >= 0)    { toggleDrawer (openDrawer); any = true; }
    if (picker.isVisible()) { picker.setVisible (false); any = true; }
    if (editor.isVisible()) { editor.onClose(); any = true; }
    if (engine.isLearning()) { engine.cancelMidiLearn(); any = true; }

    return any;
}

//==============================================================================
void AppView::copyBlock (SlotProcessor* s)
{
    BlockClip c;
    c.spec = s->getSpec();
    c.state = s->getStateSnapshot();
    c.inDb = s->getInputGainDb();
    c.outDb = s->getOutputGainDb();
    c.on = s->isEngaged();
    clipboard = std::move (c);
    showMessage ("Copied " + s->getSpec().title() + " - paste it from a block's menu or an empty slot, in any preset", 4000);
}

void AppView::pasteBlock (CellPos pos)
{
    if (! clipboard)
        return;
    const bool on = clipboard->on;
    engine.placeModule (clipboard->spec, pos, [safe = SafePointer<AppView> (this), on] (SlotProcessor* p)
    {
        if (safe != nullptr && p != nullptr && safe->engine.contains (p))
            safe->engine.setEngaged (p, on);
    }, &clipboard->state, clipboard->inDb, clipboard->outDb);
}

void AppView::showBlockMenu (SlotProcessor* s)
{
    auto pos = engine.positionOf (s);
    if (! pos)
        return;

    PopupMenu m;
    m.addItem (1, s->isEngaged() ? "Turn off" : "Turn on");
    m.addItem (2, "Edit");
    m.addItem (3, "Swap model ...");
    m.addSeparator();

    const CellPos other { pos->path, 1 - pos->row, pos->col };
    m.addItem (10, pos->row == 0 ? "Move to the parallel lane" : "Move to the main row");
    if (pos->col > 0)                          m.addItem (11, "Move left");
    if (pos->col < ChainEngine::numCols - 1)   m.addItem (12, "Move right");
    m.addSeparator();

    PopupMenu stomp;
    const int current = engine.stompIndexOf (s);
    for (int i = 0; i < ChainEngine::numStomps; ++i)
    {
        String text = "Switch " + String (i + 1);
        if (auto* there = engine.getStomp (i); there != nullptr && there != s)
            text << "  (now " << there->getSpec().title() << ")";
        stomp.addItem (20 + i, text, true, current == i);
    }
    stomp.addItem (29, "None", true, current < 0);
    m.addSubMenu ("Stomp switch", stomp);
    m.addItem (4, "Plugin window", s->getInner() != nullptr && s->getInner()->hasEditor());
    m.addSeparator();
    m.addItem (6, "Copy block");
    if (clipboard)
        m.addItem (7, "Paste " + clipboard->spec.title() + " here (replaces this block)");
    m.addSeparator();
    m.addItem (5, "Remove");

    TouchMenu::showAtMouse (m, this,
                     [safe = SafePointer<AppView> (this), s, p = *pos, other] (int r)
    {
        if (safe == nullptr || ! safe->engine.contains (s) || r == 0)
            return;

        auto& eng = safe->engine;
        auto move = [&] (CellPos to)
        {
            const auto err = eng.moveModule (s, to);
            if (err.isNotEmpty()) safe->showMessage (err, 4000);
        };

        if (r == 1)       eng.setEngaged (s, ! s->isEngaged());
        else if (r == 2)  safe->openEditor (s);
        else if (r == 3)  safe->showPicker (p, s);
        else if (r == 4)  { if (safe->onOpenPluginWindow) safe->onOpenPluginWindow (s); }
        else if (r == 6)  safe->copyBlock (s);
        else if (r == 7)  safe->pasteBlock (p);
        else if (r == 5)
        {
            safe->confirm ("Remove " + s->getSpec().title() + "?",
                           s->getSpec().title() + " (" + s->getSpec().sourceName() + ") and its scene settings, stomp switch and "
                           "expression mappings are removed from this preset.",
                           "REMOVE", true, [safe, s] { if (safe != nullptr && safe->engine.contains (s)) safe->engine.removeModule (s); });
        }
        else if (r == 10) move (other);
        else if (r == 11) move ({ p.path, p.row, p.col - 1 });
        else if (r == 12) move ({ p.path, p.row, p.col + 1 });
        else if (r >= 20 && r < 25) eng.setStomp (r - 20, s);
        else if (r == 29) { const int i = eng.stompIndexOf (s); if (i >= 0) eng.setStomp (i, nullptr); }
    });
}

void AppView::showStompMenu (SlotProcessor* s)
{
    PopupMenu m;
    const int current = engine.stompIndexOf (s);
    for (int i = 0; i < ChainEngine::numStomps; ++i)
        m.addItem (1 + i, "Stomp switch " + String (i + 1), true, current == i);
    m.addItem (99, "None", true, current < 0);

    TouchMenu::showAtMouse (m, this,
                     [safe = SafePointer<AppView> (this), s] (int r)
    {
        if (safe == nullptr || ! safe->engine.contains (s) || r == 0)
            return;
        if (r == 99)
        {
            if (const int i = safe->engine.stompIndexOf (s); i >= 0)
                safe->engine.setStomp (i, nullptr);
        }
        else
        {
            safe->engine.setStomp (r - 1, s);
        }
    });
}

void AppView::showSwitchMenu (int sw)
{
    PopupMenu m;
    const auto mode = foot.getMode();

    if (mode == FootController::Mode::scenes && sw < ChainEngine::numScenes)
    {
        showSceneMenu (sw);
        return;
    }

    if (mode == FootController::Mode::stomps && sw < ChainEngine::numStomps)
    {
        m.addSectionHeader ("Stomp switch " + String (sw + 1));
        int id = 100;
        for (auto* s : engine.getAllInOrder())
            m.addItem (id++, s->getSpec().title() + dot + s->getSpec().sourceName(), true, engine.getStomp (sw) == s);
        m.addItem (99, "None", true, engine.getStomp (sw) == nullptr);
    }
    else if (mode == FootController::Mode::looper)
    {
        showLooperBox();   // long press in LOOPER mode: the looper panel
        return;
    }
    else if (mode == FootController::Mode::setlist)
    {
        if (onShowSetlists)
            onShowSetlists();   // long press in SETLIST mode: edit the setlists
        return;
    }
    else
    {
        return;
    }

    TouchMenu::showAtMouse (m, this,
                     [safe = SafePointer<AppView> (this), sw] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        auto& eng = safe->engine;
        if (r == 99)
        {
            if (auto* p = eng.getStomp (sw))
                eng.setStomp (sw, nullptr), ignoreUnused (p);
            eng.markDirty();
        }
        else if (r >= 100)
        {
            auto all = eng.getAllInOrder();
            if (isPositiveAndBelow (r - 100, (int) all.size()))
                eng.setStomp (sw, all[(size_t) (r - 100)]);
        }
    });
}

void AppView::showSceneMenu (int scene)
{
    PopupMenu m;
    m.addSectionHeader (engine.getSceneName (scene));
    m.addItem (1, "Rename ...");
    PopupMenu copy;
    for (int i = 0; i < ChainEngine::numScenes; ++i)
        if (i != scene)
            copy.addItem (10 + i, "to " + engine.getSceneName (i));
    m.addSubMenu ("Copy this scene", copy);

    TouchMenu::showAtMouse (m, this, [safe = SafePointer<AppView> (this), scene] (int r)
    {
        if (safe == nullptr || r == 0)
            return;

        if (r == 1)
        {
            AppOverlay::askText (*safe, "Rename scene", {}, safe->engine.getSceneName (scene), [safe, scene] (const String& name)
            {
                if (safe != nullptr)
                    safe->engine.setSceneName (scene, name.toUpperCase().substring (0, 14));
            }, 14);
        }
        else if (r >= 10 && r < 10 + ChainEngine::numScenes)
        {
            safe->engine.copyScene (scene, r - 10);
        }
    });
}

Rectangle<float> AppView::sceneChipArea() const
{
    auto t = toolbarArea.toFloat().withTrimmedLeft (330.0f).withTrimmedRight (330.0f);
    return t.withSizeKeepingCentre (jmin (t.getWidth(), 340.0f), 40.0f);
}

void AppView::mouseUp (const MouseEvent& e)
{
    // the scene chip in the toolbar: rename / copy the current scene (switch holds 3-6 are click / tuner / modes)
    if (e.mouseWasClicked() && sceneChipArea().contains (e.position))
        showSceneMenu (engine.getCurrentScene());
}

void AppView::showMixBox (int path)
{
    auto box = std::make_unique<KnobBox>();
    auto* e = &engine;
    if (engine.getLane (path).active)
    {
        box->add (dbKnob ("Main row (A)", -48.0, 12.0, [e, path] { return (double) e->getLaneGainDb (path, 0); },
                          [e, path] (double v) { e->setLaneGainDb (path, 0, (float) v); }));
        box->add (dbKnob ("Lane (B)", -48.0, 12.0, [e, path] { return (double) e->getLaneGainDb (path, 1); },
                          [e, path] (double v) { e->setLaneGainDb (path, 1, (float) v); }));
    }
    box->add (dbKnob ("Output " + String (path + 1), -48.0, 12.0, [e, path] { return (double) e->getPathGainDb (path); },
                      [e, path] (double v) { e->setPathGainDb (path, (float) v); }));
    box->add (panKnob ("Pan " + String (path + 1), [e, path] { return (double) e->getPathPan (path); },
                       [e, path] (double v) { e->setPathPan (path, (float) v); }));
    box->start();
    AppOverlay::show (*this, std::move (box), "OUTPUT " + String (path + 1) + " - MIX, LEVEL AND PAN");
}

namespace
{
    /** Global output EQ: the response curve and six knobs. Changes apply at once and are kept in the app settings. */
    class OutputEqBox final : public Component, private Timer
    {
    public:
        OutputEqBox()
        {
            auto knob = [this] (const String& name, double min, double max, double def, double step,
                                std::function<double (const OutputEq::Settings&)> get, std::function<void (OutputEq::Settings&, double)> set,
                                std::function<String (double)> text)
            {
                KnobComponent::Config c;
                c.name = name;
                c.min = min; c.max = max; c.defaultValue = def; c.interval = step;
                c.get = [get] { return get (OutputEq::get().getSettings()); };
                c.set = [this, set] (double v) { auto s = OutputEq::get().getSettings(); set (s, v); s.on = true; apply (s); };
                c.commit = c.set;
                c.textFor = std::move (text);
                c.labelBelow = true;
                c.valueBelow = true;
                c.labelSize = 14.0f;
                c.valueSize = 17.0f;
                auto k = std::make_unique<KnobComponent> (c);
                addAndMakeVisible (*k);
                knobs.push_back (std::move (k));
            };
            auto db = [] (double v) { return std::abs (v) < 0.05 ? String ("0 dB") : (v > 0.0 ? "+" : "") + String (v, 1) + " dB"; };
            auto hz = [] (double v) { return v >= 1000.0 ? String (v / 1000.0, 1) + " kHz" : String (roundToInt (v)) + " Hz"; };

            knob ("LOW CUT", 0.0, 300.0, 0.0, 1.0, [] (auto& s) { return (double) s.lowCutHz; }, [] (auto& s, double v) { s.lowCutHz = v < 20.0 ? 0.0f : (float) v; },
                  [hz] (double v) { return v < 20.0 ? String ("OFF") : hz (v); });
            knob ("BASS", -12.0, 12.0, 0.0, 0.1, [] (auto& s) { return (double) s.bassDb; }, [] (auto& s, double v) { s.bassDb = (float) v; }, db);
            knob ("MID", -12.0, 12.0, 0.0, 0.1, [] (auto& s) { return (double) s.midDb; }, [] (auto& s, double v) { s.midDb = (float) v; }, db);
            knob ("MID FREQ", 200.0, 5000.0, 800.0, 10.0, [] (auto& s) { return (double) s.midHz; }, [] (auto& s, double v) { s.midHz = (float) v; }, hz);
            knob ("TREBLE", -12.0, 12.0, 0.0, 0.1, [] (auto& s) { return (double) s.trebleDb; }, [] (auto& s, double v) { s.trebleDb = (float) v; }, db);
            knob ("HIGH CUT", 2000.0, 20000.0, 20000.0, 100.0, [] (auto& s) { return (double) (s.highCutHz < 2000.0f ? 20000.0f : s.highCutHz); },
                  [] (auto& s, double v) { s.highCutHz = v >= 19999.0 ? 0.0f : (float) v; }, [hz] (double v) { return v >= 19999.0 ? String ("OFF") : hz (v); });

            onButton.setToggleState (OutputEq::get().getSettings().on, dontSendNotification);
            onButton.onClick = [this] { auto s = OutputEq::get().getSettings(); s.on = onButton.getToggleState(); apply (s); };
            resetButton.onClick = [this] { OutputEq::Settings s; apply (s); };
            addAndMakeVisible (onButton);
            addAndMakeVisible (resetButton);
            setSize (760, 400);
            startTimerHz (10);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (20, 16);
            auto top = r.removeFromTop (48);
            resetButton.setBounds (top.removeFromRight (120).reduced (0, 2));
            top.removeFromRight (10);
            onButton.setBounds (top.removeFromRight (100).reduced (0, 2));
            curveArea = r.removeFromTop (150).reduced (0, 10);
            r.removeFromTop (6);
            const int w = r.getWidth() / (int) knobs.size();
            for (auto& k : knobs)
                k->setBounds (r.removeFromLeft (w).reduced (4, 0));
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().reduced (20, 16);
            drawFittedLine (g, "OUTPUT EQ", r.removeFromTop (48).toFloat().withTrimmedRight (240.0f), Justification::centredLeft,
                            Theme::font (22.0f, true).withExtraKerningFactor (0.08f), Theme::accentInk);
            drawFittedLine (g, "For the room / PA: on every preset, not saved in them", curveArea.toFloat().translated (0.0f, -12.0f).withHeight (14.0f),
                            Justification::centredLeft, Theme::font (13.0f), Theme::faint);

            auto c = curveArea.toFloat();
            g.setColour (Theme::sunken);
            g.fillRoundedRectangle (c, 10.0f);
            const auto s = OutputEq::get().getSettings();
            auto xFor = [c] (double hz) { return c.getX() + (float) (std::log (hz / 20.0) / std::log (1000.0)) * c.getWidth(); };
            auto yFor = [c] (float db) { return c.getCentreY() - jlimit (-15.0f, 15.0f, db) / 15.0f * (c.getHeight() * 0.5f - 6.0f); };
            g.setColour (Theme::divider);
            for (double f : { 100.0, 1000.0, 10000.0 })
                g.drawVerticalLine (roundToInt (xFor (f)), c.getY() + 4.0f, c.getBottom() - 4.0f);
            g.drawHorizontalLine (roundToInt (c.getCentreY()), c.getX() + 4.0f, c.getRight() - 4.0f);

            Path p;
            for (int i = 0; i <= 120; ++i)
            {
                const double hz = 20.0 * std::pow (1000.0, i / 120.0);
                const Point<float> pt (xFor (hz), yFor (OutputEq::responseDb (s, hz)));
                if (i == 0) p.startNewSubPath (pt); else p.lineTo (pt);
            }
            g.setColour (s.on ? Theme::accent : Theme::faint);
            g.strokePath (p, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
            for (auto [f, t] : { std::pair<double, const char*> { 100.0, "100" }, { 1000.0, "1k" }, { 10000.0, "10k" } })
                drawFittedLine (g, t, { xFor (f) + 4.0f, c.getBottom() - 20.0f, 40.0f, 16.0f }, Justification::centredLeft, Theme::font (12.0f, true), Theme::faint);
        }

    private:
        void apply (const OutputEq::Settings& s)
        {
            OutputEq::get().setSettings (s);
            AppSettings::get().setValue ("outputEq", OutputEq::toText (s));
            onButton.setToggleState (s.on, dontSendNotification);
            repaint();
        }

        void timerCallback() override
        {
            for (auto& k : knobs)
                k->refresh();
        }

        std::vector<std::unique_ptr<KnobComponent>> knobs;
        BarButton onButton { "ON", true }, resetButton { "RESET" };
        Rectangle<int> curveArea;
    };

    /** Plays-and-measures button: MATCH LEVEL sets this preset's master level so it plays as loud as the target,
        SET AS TARGET makes this preset's loudness the target for the others. */
    class MatchButton final : public BarButton, private Timer
    {
    public:
        MatchButton (ChainEngine& e, bool target) : BarButton (target ? "SET AS TARGET" : "MATCH LEVEL"), engine (e), setsTarget (target)
        {
            setFontSize (15.0f);
            onClick = [this] { if (! isTimerRunning()) begin(); };
        }

        ~MatchButton() override
        {
            if (isTimerRunning())
                LevelMatch::get().stop();
        }

    private:
        void begin()
        {
            LevelMatch::get().start();
            started = Time::getMillisecondCounter();
            setButtonText ("PLAY NOW ...");
            startTimerHz (5);
        }

        void timerCallback() override
        {
            const auto [played, db] = LevelMatch::get().read();
            const double elapsed = (Time::getMillisecondCounter() - started) / 1000.0;
            if (played < 6.0 && elapsed < 15.0)
            {
                setButtonText ("PLAY  " + String (jmax (0, (int) std::ceil (6.0 - played))) + " s");
                return;
            }

            stopTimer();
            LevelMatch::get().stop();
            if (played < 3.0)
            {
                setButtonText ("PLAY MORE");
                return;
            }

            if (setsTarget)
            {
                AppSettings::get().setValue ("levelTarget", (double) db);
                setButtonText ("TARGET " + String (db, 1) + " dB");
                return;
            }

            const float target = (float) (double) AppSettings::get().getValue ("levelTarget", -18.0);
            const float diff = jlimit (-18.0f, 18.0f, target - db);
            auto& master = engine.getMaster();
            master.setGainDb (jlimit (-60.0f, 12.0f, master.getGainDb() + diff));
            engine.markDirty();
            setButtonText ((diff >= 0.0f ? "MATCHED +" : "MATCHED ") + String (diff, 1) + " dB");
        }

        ChainEngine& engine;
        const bool setsTarget;
        uint32 started = 0;
    };
}

void AppView::showMasterBox()
{
    auto box = std::make_unique<KnobBox>();
    auto* e = &engine;
    box->add (dbKnob ("Master", -60.0, 12.0, [e] { return (double) e->getMaster().getGainDb(); },
                      [e] (double v) { e->getMaster().setGainDb ((float) v); e->markDirty(); }));
    auto mute = std::make_unique<BarButton> ("MUTE", true, Theme::danger);
    mute->setToggleState (engine.getMaster().isMuted(), dontSendNotification);
    auto* m = mute.get();
    mute->onClick = [e, m] { e->getMaster().setMuted (m->getToggleState()); };
    box->addButton (std::move (mute));
    box->addButton (std::make_unique<MatchButton> (engine, false));
    box->addButton (std::make_unique<MatchButton> (engine, true));
    auto eq = std::make_unique<BarButton> ("OUTPUT EQ", false);
    eq->setFontSize (15.0f);
    eq->onClick = [this]
    {
        AppOverlay::dismiss (nullptr);
        AppOverlay::show (*this, std::make_unique<OutputEqBox>(), "OUTPUT EQ");
    };
    if (OutputEq::get().getSettings().on)
        eq->setTextColour (Theme::accentInk);
    box->addButton (std::move (eq));
    box->start();
    AppOverlay::show (*this, std::move (box), "MASTER");
}

namespace
{
    /** Where the CPU goes: the audio callback, each block, the last preset load. */
    class CpuBox final : public Component, private Timer
    {
    public:
        explicit CpuBox (ChainEngine& e) : engine (e)
        {
            setSize (520, 184 + 34 * jmin (10, engine.getNumSlots()));
            startTimerHz (4);
        }

        void paint (Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (22.0f, 16.0f);
            auto line = [&] (const String& left, const String& right, Colour c, float size, bool bold)
            {
                auto l = r.removeFromTop (size + 14.0f);
                drawFittedLine (g, left, l, Justification::centredLeft, Theme::font (size, bold), c);
                drawFittedLine (g, right, l, Justification::centredRight, Theme::font (size, true), c);
            };

            line ("Audio processing (whole app)", String (roundToInt (engine.getAudioCpu() * 100.0f)) + " %", Theme::text, 20.0f, true);
            line ("Plugin instances", String (engine.getNumInstances()) + " for " + String (engine.getNumSlots()) + " blocks, "
                    + String (engine.getNumProcessingBlocks()) + " processing"
                    + (engine.getNumSpareInstances() > 0 ? "  (+" + String (engine.getNumSpareInstances()) + " spare, asleep)" : String()),
                  Theme::dim2, 16.0f, false);
            line ("Last preset load", engine.getLastLoadReport().isEmpty() ? String ("-") : engine.getLastLoadReport(), Theme::dim2, 16.0f, false);

            // latency: what the player hears - interface in + out (buffers, converters) plus what the blocks add
            auto* dev = engine.getAudioDevice();
            const double sr = dev != nullptr ? jmax (1.0, dev->getCurrentSampleRate()) : 0.0;
            const auto ms = [sr] (int samples) { return sr > 0.0 ? String (1000.0 * samples / sr, 1) + " ms" : String (samples) + " samples"; };
            const int chain = engine.getTotalLatencySamples();
            if (dev != nullptr)
            {
                const int io = dev->getInputLatencyInSamples() + dev->getOutputLatencyInSamples();
                line ("Latency (round trip)", ms (io + chain) + "  (interface " + ms (io) + ", blocks " + ms (chain) + ")",
                      chain > 0 ? Theme::text2 : Theme::dim2, 16.0f, false);
            }
            else
            {
                line ("Latency added by the blocks", ms (chain), Theme::dim2, 16.0f, false);
            }
            r.removeFromTop (6.0f);

            int n = 0;
            for (auto* s : engine.getAllInOrder())
            {
                if (++n > 10) break;
                const float load = s->getCpuLoad() * 100.0f;
                String right = s->isProcessing() ? String (load, 1) + " %" : String ("off - asleep");
                if (s->isGuest())
                    right = s->getHost() != nullptr ? "in " + s->getHost()->getSpec().title() + "'s instance" : String ("loading");
                else if (s->isShared())
                    right << " (" << (int) s->getGuests().size() + 1 << " blocks)";
                if (s->getLatencySamples() > 0)
                    right << "  +" << ms (s->getLatencySamples());
                line (s->getSpec().title() + "  " + s->getSpec().sourceName(), right,
                      s->isProcessing() || s->isGuest() ? Theme::text2 : Theme::faint, 16.0f, false);
            }
        }

    private:
        void timerCallback() override { repaint(); }
        ChainEngine& engine;
    };
}

void AppView::showCpuBox()
{
    AppOverlay::show (*this, std::make_unique<CpuBox> (engine), "CPU");
}

void AppView::showMetronomeBox()
{
    AppOverlay::show (*this, std::make_unique<MetronomeBox> (engine), "METRONOME");
}

void AppView::showLooperBox()
{
    auto box = std::make_unique<LooperBox>();
    box->onSaveLoop = [this] { saveLoop(); };
    box->onToggleRecording = [this] { toggleRecording(); };
    box->onMessage = [this] (const String& m) { showMessage (m, 7000); };
    box->onShowLibrary = [this] { showLoops(); };
    AppOverlay::show (*this, std::move (box), "LOOPER AND RECORDING");
}

void AppView::saveLoop()
{
    if (! Looper::get().hasLoop())
    {
        showMessage ("There is no loop to save yet.", 4000);
        return;
    }

    const auto file = Looper::newLoopFile();
    const auto error = Looper::get().save (file);
    showMessage (error.isNotEmpty() ? error : "Loop saved: " + file.getFullPathName(), 8000);
}

void AppView::toggleRecording()
{
    auto& rec = Recorder::get();
    if (rec.isRecording())
    {
        rec.stop();
        showMessage ("Recording saved: " + rec.getFile().getFullPathName(), 9000);
        return;
    }

    const auto error = rec.start();
    showMessage (error.isNotEmpty() ? error : "Recording the output to " + rec.getFile().getFileName(), 5000);
}

//==============================================================================
Rectangle<int> AppView::contentArea() const
{
    return { 16, HeaderBar::height + 70, getWidth() - 32, getHeight() - HeaderBar::height - FooterBar::height - 78 };
}

void AppView::resized()
{
    header.setBounds (0, 0, getWidth(), HeaderBar::height);
    footer.setBounds (0, getHeight() - FooterBar::height, getWidth(), FooterBar::height);

    toolbarArea = { 16, HeaderBar::height + 12, getWidth() - 32, 48 };
    auto t = toolbarArea;
    viewToggle.setBounds (t.removeFromLeft (310));
    compareButton.setBounds (t.getX() + 10, t.getY() + 2, 86, t.getHeight() - 4);
    pathTabs.setBounds (t.removeFromRight (310));
    addInput2.setBounds (toolbarArea.withTrimmedLeft (toolbarArea.getWidth() - 230));

    const auto content = contentArea();
    grid.setBounds (content);
    gear.setBounds (content);

    const auto overlay = Rectangle<int> (0, HeaderBar::height, getWidth(), getHeight() - HeaderBar::height - FooterBar::height);
    editor.setBounds (overlay);
    picker.setBounds (0, 0, getWidth(), getHeight() - FooterBar::height);
    tuner.setBounds (getLocalBounds());
    stage.setBounds (getLocalBounds());
    placeAlert();
    modeFlash->setBounds (getLocalBounds());
    menuBackdrop.setBounds (getLocalBounds());
    if (menuPanel != nullptr)
        menuPanel->setBounds (getLocalBounds().reduced (16, 14));

    backdrop.setBounds (0, 0, getWidth(), getHeight() - FooterBar::height);
    drawer.setBounds (overlay.reduced (16, 10));
    if (confirmBox != nullptr)
        confirmBox->setBounds (getLocalBounds());
}

void AppView::paint (Graphics& g)
{
    g.fillAll (Theme::bg);

    // current scene in the toolbar (the footswitches show it too)
    const int sc = engine.getCurrentScene();
    const auto colour = FootController::sceneColour (sc);
    auto chip = sceneChipArea();
    g.setColour (colour.withAlpha (0.12f));
    g.fillRoundedRectangle (chip, 20.0f);
    g.setColour (colour);
    g.drawRoundedRectangle (chip.reduced (1.0f), 20.0f, 2.0f);
    String text = "SCENE " + String::charToString ((juce_wchar) ('A' + sc));
    if (engine.getSceneName (sc) != text)
        text << dot << engine.getSceneName (sc);
    drawFittedLine (g, text, chip.reduced (16.0f, 0.0f), Justification::centred, Theme::font (17.0f, true).withExtraKerningFactor (0.06f), colour.brighter (0.4f));
}

void AppView::paintOverChildren (Graphics& g)
{
    String text = message;
    Colour c = Theme::accent;

    if (engine.isLearning())
    {
        text = "MIDI LEARN: move an expression pedal (or send a CC) - tap anywhere outside to cancel";
        c = Theme::warn;
    }

    if (text.isEmpty() || tuner.isVisible())
        return;

    const auto f = Theme::font (18.0f, true);
    const float w = jmin ((float) getWidth() - 80.0f, GlyphArrangement::getStringWidth (f, text) + 60.0f);
    auto r = Rectangle<float> (((float) getWidth() - w) * 0.5f, (float) (getHeight() - FooterBar::height) - 70.0f, w, 52.0f);
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (r, 14.0f);
    g.setColour (c);
    g.drawRoundedRectangle (r.reduced (1.0f), 14.0f, 2.0f);
    drawFittedLine (g, text, r.reduced (20.0f, 0.0f), Justification::centred, f, Theme::text);
}
