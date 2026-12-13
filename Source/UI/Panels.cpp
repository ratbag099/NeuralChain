#include "Settings/AppSettings.h"
#include "UI/Panels.h"
#include "UI/Overlay.h"
#include "UI/ExpressionBox.h"
#include "Plugins/WineBridge.h"

DrawerFrame::DrawerFrame()
{
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);
}

void DrawerFrame::setContent (Component* c, const String& t)
{
    if (content != nullptr)
        removeChildComponent (content);

    content = c;
    title = t;

    if (content != nullptr)
        addAndMakeVisible (content);

    resized();
    repaint();
}

void DrawerFrame::resized()
{
    auto r = getLocalBounds().reduced (16, 10);
    auto header = r.removeFromTop (56);
    closeButton.setBounds (header.removeFromRight (140));
    r.removeFromTop (8);

    if (content != nullptr)
        content->setBounds (r);
}

void DrawerFrame::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (r.translated (0.0f, -3.0f), 16.0f);
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (r, 16.0f);
    g.setColour (Theme::outline.brighter (0.2f));
    g.drawRoundedRectangle (r.reduced (0.5f), 16.0f, 1.0f);

    g.setColour (Theme::text);
    g.setFont (Theme::font (22.0f, true));
    g.drawText (title, 20, 10, getWidth() - 200, 56, Justification::centredLeft, true);
}

//==============================================================================
struct ModuleParamsPanel::Row final : public Component
{
    // a control of the module
    Row (ChainEngine& e, SlotProcessor* s, ModuleControls::Control c) : engine (&e), slot (s), control (std::move (c))
    {
        if (control.isToggle)
        {
            toggle = std::make_unique<BarButton> ("OFF", true);
            toggle->onClick = [this]
            {
                engine->setControl (slot, control, toggle->getToggleState() ? 1.0f : 0.0f, true);
                poll();
            };
            addAndMakeVisible (*toggle);
        }
        else
        {
            makeSlider (0.0, 1.0);
            slider->onDragStart   = [this] { slot->beginGesture (control); };
            slider->onValueChange = [this] { engine->setControl (slot, control, (float) slider->getValue(), ! slider->isMouseButtonDown());
                                             valueText = slot->getControlText (control, (float) slider->getValue()); repaint(); };
            slider->onDragEnd     = [this] { engine->setControl (slot, control, (float) slider->getValue(), true); slot->endGesture (control); };
        }

        label = control.label;
        poll();
    }

    // module input / output gain (dB)
    Row (ChainEngine& e, SlotProcessor* s, bool isInput) : engine (&e), slot (s), gainRow (isInput ? 1 : 2)
    {
        label = isInput ? "Module input" : "Module output";
        makeSlider (-24.0, 24.0);
        slider->setDoubleClickReturnValue (true, 0.0);
        slider->onValueChange = [this]
        {
            const float v = (float) slider->getValue();
            engine->setBlockGainDb (slot, gainRow == 1, v);
            valueText = String (v, 1) + " dB";
            repaint();
        };
        poll();
    }

    void makeSlider (double min, double max)
    {
        slider = std::make_unique<Slider> (Slider::LinearHorizontal, Slider::NoTextBox);
        slider->setRange (min, max);
        slider->setViewportIgnoreDragFlag (true);
        addAndMakeVisible (*slider);
    }

    void poll()
    {
        if (gainRow != 0)
        {
            const float v = gainRow == 1 ? slot->getInputGainDb() : slot->getOutputGainDb();
            if (! slider->isMouseButtonDown())
                slider->setValue (v, dontSendNotification);
            valueText = String (v, 1) + " dB";
            repaint();
            return;
        }

        const auto v = slot->getControlValue (control);
        editable = v.editable;

        if (toggle != nullptr)
        {
            toggle->setToggleState (v.normalised > 0.5f, dontSendNotification);
            toggle->setButtonText (v.normalised > 0.5f ? "ON" : "OFF");
            toggle->setEnabled (editable);
        }
        else if (! slider->isMouseButtonDown())
        {
            slider->setValue (v.normalised, dontSendNotification);
            slider->setEnabled (editable);
            valueText = v.text;
        }

        repaint();
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 4);
        r.removeFromLeft (220);
        r.removeFromRight (130);

        if (toggle != nullptr)
            toggle->setBounds (r.removeFromLeft (110));
        else
            slider->setBounds (r);
    }

    void paint (Graphics& g) override
    {
        g.setColour (Colours::white.withAlpha (0.03f));
        g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f);

        g.setColour (editable ? Theme::text : Theme::dim);
        g.setFont (Theme::font (16.0f));
        g.drawFittedText (label, 12, 0, 206, getHeight(), Justification::centredLeft, 1, 0.8f);

        g.setColour (Theme::text);
        g.setFont (Theme::font (15.0f, true));
        g.drawFittedText (toggle != nullptr ? String() : valueText, getWidth() - 132, 0, 122, getHeight(), Justification::centredRight, 1, 0.8f);

        if (! editable)
        {
            g.setColour (Theme::dim);
            g.setFont (Theme::font (15.0f));
            g.drawText ("plugin window only", getWidth() - 132, getHeight() - 16, 122, 14, Justification::centredRight);
        }
    }

    ChainEngine* engine;
    SlotProcessor* slot;
    ModuleControls::Control control;
    int gainRow = 0;
    String label, valueText;
    bool editable = true;
    std::unique_ptr<Slider> slider;
    std::unique_ptr<BarButton> toggle;
};

ModuleParamsPanel::ModuleParamsPanel (ChainEngine& e) : engine (e)
{
    windowButton.onClick = [this] { if (slot != nullptr && onOpenPluginWindow) onOpenPluginWindow (slot); };
    sourceButton.onClick = [this] { if (slot != nullptr && onChangeSource) onChangeSource (slot); };
    allButton.onClick = [this]
    {
        allParams.setSlot (allButton.getToggleState() ? slot : nullptr);
        resized();
    };

    for (auto* b : { &windowButton, &sourceButton, &allButton })
        addAndMakeVisible (*b);

    viewport.setViewedComponent (&list, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (viewport);
    addChildComponent (allParams);

    startTimerHz (10);
}

ModuleParamsPanel::~ModuleParamsPanel()
{
    stopTimer();
    rows.clear();
    allParams.setSlot (nullptr);
    viewport.setViewedComponent (nullptr, false);
}

void ModuleParamsPanel::setSlot (SlotProcessor* s)
{
    slot = s;
    allButton.setToggleState (false, dontSendNotification);
    allParams.setSlot (nullptr);
    rebuildRows();
    resized();
    repaint();
}

void ModuleParamsPanel::rebuildRows()
{
    rows.clear();

    if (slot == nullptr)
        return;

    rows.add (new Row (engine, slot, true));
    rows.add (new Row (engine, slot, false));

    for (auto& c : slot->getControls())
        rows.add (new Row (engine, slot, c));

    for (auto* r : rows)
        list.addAndMakeVisible (r);
}

void ModuleParamsPanel::timerCallback()
{
    if (! isShowing() || slot == nullptr)
        return;

    const auto view = viewport.getViewArea();
    for (auto* r : rows)
        if (r->getBounds().intersects (view))
            r->poll();
}

void ModuleParamsPanel::resized()
{
    auto r = getLocalBounds();
    auto header = r.removeFromTop (50);
    allButton.setBounds (header.removeFromRight (250).reduced (0, 3));
    header.removeFromRight (8);
    windowButton.setBounds (header.removeFromRight (180).reduced (0, 3));
    header.removeFromRight (8);
    sourceButton.setBounds (header.removeFromRight (120).reduced (0, 3));
    r.removeFromTop (8);

    const bool showAll = allButton.getToggleState() && slot != nullptr;
    allParams.setVisible (showAll);
    viewport.setVisible (! showAll);
    allParams.setBounds (r);
    viewport.setBounds (r);

    const int w = viewport.getMaximumVisibleWidth();
    int y = 0;
    for (auto* row : rows)
    {
        row->setBounds (0, y, w, 50);
        y += 54;
    }
    list.setSize (w, jmax (y, 1));

    for (auto* b : { &windowButton, &sourceButton, &allButton })
        b->setEnabled (slot != nullptr && ! slot->isPlaceholder());
}

void ModuleParamsPanel::paint (Graphics& g)
{
    g.setColour (Theme::text);
    g.setFont (Theme::font (18.0f, true));

    if (slot == nullptr)
    {
        g.setColour (Theme::dim);
        g.drawFittedText ("Tap a module on the chain to see its parameters.", getLocalBounds().withTrimmedTop (60), Justification::centredTop, 2);
        return;
    }

    const auto& spec = slot->getSpec();
    g.drawText (spec.title() + "  -  " + spec.sourceName(), 0, 0, getWidth() - 580, 50, Justification::centredLeft, true);
}

//==============================================================================
PluginsPanel::PluginsPanel (KnownPluginList& list, PluginScanner& s, ModuleCatalog& c)
    : scanner (s), catalog (c), browser (list, s)
{
    addAndMakeVisible (browser);

    retryButton.onClick = [this]
    {
        scanner.retrySkipped();
        updateInfo();
    };
    addAndMakeVisible (retryButton);

    catalog.addChangeListener (this);
    updateInfo();
    updateBottles();
    startTimerHz (2);
}

void PluginsPanel::updateBottles()
{
    if (! WineBridge::isSupported())
        return;

    auto text = WineBridge::describeStatus();
    if (const auto last = scanner.getBottlesSummary(); last.isNotEmpty())
        text << "Last scan: " << last.fromFirstOccurrenceOf ("Bottles: ", false, false) << "\n";

    if (text != bottlesText)
    {
        bottlesText = text;
        repaint();
    }
}

PluginsPanel::~PluginsPanel()
{
    stopTimer();
    catalog.removeChangeListener (this);
}

void PluginsPanel::changeListenerCallback (ChangeBroadcaster*)
{
    updateInfo();
}

void PluginsPanel::timerCallback()
{
    if (isShowing())
        updateInfo();
}

void PluginsPanel::updateInfo()
{
    String info;
    const auto status = scanner.getStatusText();

    if (scanner.isScanning())
        info << (status.isNotEmpty() ? status : String ("Scanning ...")) << "\n\n";

    if (wasScanning && ! scanner.isScanning() && isShowing())
        updateBottles();   // the scan linked new Bottles plugins
    wasScanning = scanner.isScanning();

    info << "Modules found in " << catalog.getNumPlugins() << " plugins:\n"
         << "  " << (int) catalog.forRole (ModuleRole::amp).size() << " amps,  "
         << (int) catalog.forRole (ModuleRole::cab).size() << " cabs,  "
         << (int) catalog.forRole (ModuleRole::eq).size() << " EQs\n"
         << "  " << (int) catalog.forRole (ModuleRole::pre).size() << " pre FX,  "
         << (int) catalog.forRole (ModuleRole::post).size() << " post FX pedals\n";

    if (! catalog.getUnsupported().isEmpty())
        info << "\nCannot be split into modules (whole plugin only):\n  " << catalog.getUnsupported().joinIntoString (", ") << "\n";

    String skippedList;
    const auto skipped = scanner.getSkipped();
    for (auto& s : skipped)
        skippedList << File (s.path).getFileNameWithoutExtension() << "\n    " << s.reason << "\n";

    retryButton.setEnabled (! skipped.empty() && ! scanner.isScanning());

    if (info != infoText || skippedList != skippedText)
    {
        infoText = info;
        skippedText = skippedList;
        repaint();
    }
}

void PluginsPanel::resized()
{
    auto r = getLocalBounds();
    infoArea = r.removeFromRight (jmin (420, r.getWidth() / 3));
    r.removeFromRight (16);
    browser.setBounds (r);
    retryButton.setBounds (infoArea.removeFromBottom (48).removeFromLeft (220));
}

void PluginsPanel::paint (Graphics& g)
{
    auto r = infoArea.reduced (4, 0);

    g.setColour (Theme::text);
    g.setFont (Theme::font (16.0f));
    auto infoBox = r.removeFromTop (190);
    g.drawFittedText (infoText, infoBox, Justification::topLeft, 12, 0.9f);

    if (bottlesText.isNotEmpty())
    {
        // Linux: Windows plugins from Bottles through yabridge
        g.setColour (Theme::text);
        g.setFont (Theme::font (16.0f, true));
        g.drawText ("Windows plugins (Bottles)", r.removeFromTop (26), Justification::centredLeft);
        g.setColour (bottlesText.contains ("NOT installed") ? Theme::warn : Theme::text2);
        g.setFont (Theme::font (15.0f));
        g.drawFittedText (bottlesText, r.removeFromTop (150), Justification::topLeft, 11, 0.85f);
        r.removeFromTop (6);
    }

    g.setColour (Theme::text);
    g.setFont (Theme::font (16.0f, true));
    g.drawText ("Skipped plugins", r.removeFromTop (26), Justification::centredLeft);

    g.setColour (skippedText.isEmpty() ? Theme::dim : Theme::warn);
    g.setFont (Theme::font (15.0f));
    g.drawFittedText (skippedText.isEmpty() ? String ("None - every plugin loaded during the scan.") : skippedText,
                      r.withTrimmedBottom (8), Justification::topLeft, 20, 0.9f);
}

//==============================================================================
MidiPanel::MidiPanel (FootController& f, ChainEngine& e) : foot (f), engine (e)
{
    channelBox.addItem ("Any channel", 1);
    for (int ch = 1; ch <= 16; ++ch)
        channelBox.addItem ("Channel " + String (ch), ch + 1);
    channelBox.onChange = [this] { foot.getConfig().channel = channelBox.getSelectedId() - 1; foot.saveConfig(); };
    addAndMakeVisible (channelBox);

    // press the controller's switches 1-6 in turn
    learnButton.setFontSize (15.0f);
    learnButton.onClick = [this]
    {
        if (foot.getLearningSwitch() >= 0) foot.stopLearningSwitches();
        else                               foot.startLearningSwitches();
    };
    addAndMakeVisible (learnButton);

    for (int i = 0; i < FootController::numSwitches; ++i)
    {
        auto* b = ccBoxes.add (new ComboBox());
        for (int cc = 0; cc < 128; ++cc)
            b->addItem ("CC " + String (cc), cc + 1);
        b->onChange = [this, b, i] { foot.setSwitchCC (i, b->getSelectedId() - 1); };
        addAndMakeVisible (b);
    }

    switchType.setFontSize (15.0f);
    switchType.onChange = [this] (int i) { foot.getConfig().toggleSwitches = i == 1; foot.saveConfig(); };
    addAndMakeVisible (switchType);

    pcButton.onClick = [this] { foot.getConfig().programChangeLoadsPreset = pcButton.getToggleState(); foot.saveConfig(); };
    clockButton.onClick = [this] { foot.getConfig().clockSetsTempo = clockButton.getToggleState(); foot.saveConfig(); };
    holdLess.onClick = [this] { foot.getConfig().holdMs = jmax (300, foot.getConfig().holdMs - 100); foot.saveConfig(); repaint(); };
    holdMore.onClick = [this] { foot.getConfig().holdMs = jmin (2000, foot.getConfig().holdMs + 100); foot.saveConfig(); repaint(); };

    for (auto* b : { &pcButton, &clockButton, &holdLess, &holdMore })
    {
        b->setFontSize (15.0f);
        addAndMakeVisible (*b);
    }

    foot.addChangeListener (this);
    engine.addChangeListener (this);
    refresh();
    startTimerHz (8);
}

MidiPanel::~MidiPanel()
{
    stopTimer();
    foot.removeChangeListener (this);
    engine.removeChangeListener (this);
}

void MidiPanel::refresh()
{
    foot.refreshInputs();
    deviceButtons.clear();

    for (auto& name : foot.getInputNames())
    {
        auto* b = deviceButtons.add (new BarButton (name, true));
        b->setFontSize (15.0f);
        b->setToggleState (foot.isInputEnabled (name), dontSendNotification);
        b->onClick = [this, b, name] { foot.setInputEnabled (name, b->getToggleState()); };
        addAndMakeVisible (b);
    }

    auto& c = foot.getConfig();
    channelBox.setSelectedId (c.channel + 1, dontSendNotification);
    for (int i = 0; i < FootController::numSwitches; ++i)
        ccBoxes[i]->setSelectedId (c.ccs[(size_t) i] + 1, dontSendNotification);
    switchType.setSelected (c.toggleSwitches ? 1 : 0);
    pcButton.setToggleState (c.programChangeLoadsPreset, dontSendNotification);
    clockButton.setToggleState (c.clockSetsTempo, dontSendNotification);
    updateLearnButton();

    refreshMaps();
    resized();
    repaint();
}

void MidiPanel::refreshMaps()
{
    mapButtons.clear();
    const auto& maps = engine.getExpressionMaps();

    for (int i = 0; i < (int) maps.size(); ++i)
    {
        String what = "missing block";
        if (auto* p = engine.byId (maps[(size_t) i].blockId))
        {
            what = p->getSpec().title();
            if (auto ctl = p->findControl (maps[(size_t) i].key))
                what << " " << ctl->label;
        }

        auto* b = mapButtons.add (new BarButton ("CC " + String (maps[(size_t) i].cc) + "  >  " + what + "     (tap to set up)"));
        b->setFontSize (15.0f);
        b->onClick = [this, i, b]
        {
            // the pedal setup: heel / toe, range, curve, live view - and REMOVE
            AppOverlay::show (*this, std::make_unique<ExpressionBox> (engine, i), "EXPRESSION PEDAL");
        };
        addAndMakeVisible (b);
    }

    resized();
}

void MidiPanel::updateLearnButton()
{
    const int step = foot.getLearningSwitch();
    learnButton.setButtonText (step >= 0 ? "PRESS SWITCH " + String (step + 1) + "  (TAP TO STOP)" : String ("LEARN SWITCHES"));
    learnButton.setFilled (step >= 0);
}

void MidiPanel::timerCallback()
{
    updateLearnButton();

    const auto text = foot.getLastMessageText();
    if (text != shownMessage)
    {
        shownMessage = text;
        repaint();
    }
}

void MidiPanel::resized()
{
    auto r = getLocalBounds();
    devicesArea = r.removeFromLeft (330);
    r.removeFromLeft (24);
    setupArea = r.removeFromLeft (420);
    r.removeFromLeft (24);
    mapsArea = r;

    auto d = devicesArea.withTrimmedTop (34);
    clockButton.setBounds (d.removeFromBottom (44));
    d.removeFromBottom (8);
    pcButton.setBounds (d.removeFromBottom (44));
    d.removeFromBottom (12);
    for (auto* b : deviceButtons)
    {
        b->setBounds (d.removeFromTop (56));
        d.removeFromTop (8);
    }

    auto s = setupArea.withTrimmedTop (34);
    {
        auto row = s.removeFromTop (56);
        channelBox.setBounds (row.removeFromLeft (170));
        row.removeFromLeft (10);
        learnButton.setBounds (row);
    }
    s.removeFromTop (10);
    auto ccRow1 = s.removeFromTop (56);
    s.removeFromTop (6);
    auto ccRow2 = s.removeFromTop (56);
    for (int i = 0; i < FootController::numSwitches; ++i)
    {
        auto& row = i < 3 ? ccRow1 : ccRow2;
        auto cell = row.removeFromLeft (140);
        ccBoxes[i]->setBounds (cell.withTrimmedLeft (34).reduced (2, 0));
    }
    s.removeFromTop (10);
    switchType.setBounds (s.removeFromTop (56));
    s.removeFromTop (10);
    holdArea = s.removeFromTop (56);
    holdLess.setBounds (holdArea.withTrimmedLeft (230).removeFromLeft (50));
    holdMore.setBounds (holdArea.withTrimmedLeft (290).removeFromLeft (50));

    auto m = mapsArea.withTrimmedTop (34);
    for (auto* b : mapButtons)
    {
        b->setBounds (m.removeFromTop (56));
        m.removeFromTop (6);
    }
}

void MidiPanel::paint (Graphics& g)
{
    const auto head = Theme::font (16.0f, true).withExtraKerningFactor (0.05f);
    g.setColour (Theme::dim);
    g.setFont (head);
    g.drawText ("MIDI INPUTS", devicesArea.removeFromTop (30), Justification::centredLeft);
    g.drawText ("FOOT CONTROLLER", setupArea.withHeight (30), Justification::centredLeft);
    g.drawText ("EXPRESSION / CC MAPPINGS (THIS PRESET)", mapsArea.withHeight (30), Justification::centredLeft);

    if (deviceButtons.isEmpty())
    {
        g.setFont (Theme::font (15.0f));
        g.drawFittedText ("No MIDI inputs found. Connect the Live Logic by USB and reopen MIDI.", devicesArea.withHeight (60), Justification::topLeft, 3);
    }

    // switch labels next to the CC boxes
    g.setColour (Theme::text2);
    g.setFont (Theme::font (15.0f, true));
    for (int i = 0; i < FootController::numSwitches; ++i)
    {
        auto b = ccBoxes[i]->getBounds();
        g.drawText ("SW" + String (i + 1), b.getX() - 34, b.getY(), 32, b.getHeight(), Justification::centredLeft);
    }
    g.drawText ("Hold time  " + String (foot.getConfig().holdMs) + " ms", holdArea.withWidth (220), Justification::centredLeft);

    auto info = mapsArea.withTrimmedTop (34 + 50 * jmax (0, mapButtons.size()));
    g.setColour (engine.isLearning() ? Theme::warn : Theme::dim);
    g.setFont (Theme::font (15.0f));
    g.drawFittedText (engine.isLearning() ? String ("MIDI learn: move the expression pedal (or send any CC) now ...")
                                          : String ("Long-press a knob and choose MIDI learn to map an expression pedal."),
                      info.removeFromTop (44), Justification::topLeft, 2);

    info.removeFromTop (6);
    g.setColour (Theme::dim);
    g.drawText ("Last message", info.removeFromTop (22), Justification::centredLeft);
    g.setColour (shownMessage.isEmpty() ? Theme::faint : Theme::accentInk);
    g.drawFittedText (shownMessage.isEmpty() ? String ("nothing yet") : shownMessage, info.removeFromTop (44), Justification::topLeft, 2);

    info.removeFromTop (8);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (15.0f));
    g.drawFittedText (String ("Blackstar Live Logic: set the rear switch to CUSTOM and the switches to MOMENTARY in the Live Logic "
                              "editor. Switch 1 on the pedal should light switch 1 here - if not, tap LEARN SWITCHES and press "
                              "the pedal's switches 1 to 6. A hold of switch 5 opens the tuner, a hold of switch 6 changes the mode. "
                              "PATCH mode also works: its program changes load presets (bank x 4 + switch)."),
                      info, Justification::topLeft, 7);
}

//==============================================================================
AudioPanel::AudioPanel (AudioDeviceManager& dm, ChainEngine& e)
    : engine (e), selector (dm, 0, 2, 0, 8, false, false, false, false)   // up to 8 outputs: metronome on its own pair
{
    addAndMakeVisible (selector);

    inputMode.setFontSize (15.0f);
    inputMode.setSelected (engine.getInput().getInputMode());
    inputMode.onChange = [this] (int i) { engine.getInput().setInputMode (i); engine.markDirty(); };
    addAndMakeVisible (inputMode);

    auto knob = [this] (const String& name, double min, double max, double def, std::function<double()> get,
                        std::function<void (double)> set, std::function<String (double)> text)
    {
        KnobComponent::Config c;
        c.name = name;
        c.min = min; c.max = max; c.defaultValue = def;
        c.get = std::move (get);
        c.set = set;
        c.commit = set;
        c.textFor = std::move (text);
        c.labelRight = true;
        c.labelSize = 13.0f;
        c.valueSize = 19.0f;
        auto k = std::make_unique<KnobComponent> (c);
        addAndMakeVisible (*k);
        return k;
    };

    auto db = [] (double v) { return String (v, 1) + " dB"; };
    inGain = knob ("Input 1 level", -24.0, 24.0, 0.0, [this] { return (double) engine.getInput().getGainDb(); },
                   [this] (double v) { engine.getInput().setGainDb ((float) v); engine.markDirty(); }, db);
    path2Gain = knob ("Input 2 path level", -48.0, 12.0, 0.0, [this] { return (double) engine.getPathGainDb (1); },
                      [this] (double v) { engine.setPathGainDb (1, (float) v); }, db);
    refPitch = knob ("Tuner reference", 430.0, 450.0, 440.0, [] { return (double) Tuner::get().getReferenceHz(); },
                     [] (double v) { Tuner::get().setReferenceHz ((float) v); AppSettings::get().setValue ("tunerRef", v); }, [] (double v) { return "A = " + String (v, 0) + " Hz"; });

    auto panText = [] (double v)
    {
        const int pct = roundToInt (std::abs (v) * 100.0);
        return pct == 0 ? String ("Centre") : (v < 0.0 ? "L " : "R ") + String (pct);
    };
    pan1 = knob ("Input 1 pan", -1.0, 1.0, 0.0, [this] { return (double) engine.getPathPan (0); },
                 [this] (double v) { engine.setPathPan (0, (float) v); }, panText);
    pan2 = knob ("Input 2 pan", -1.0, 1.0, 0.0, [this] { return (double) engine.getPathPan (1); },
                 [this] (double v) { engine.setPathPan (1, (float) v); }, panText);
    sparesKnob = knob ("Spare instances", 0.0, 8.0, 3.0, [this] { return (double) engine.getMaxSpareInstances(); },
                       [this] (double v)
                       {
                           engine.setMaxSpareInstances (roundToInt (v));
                           AppSettings::get().setValue ("spareInstances", roundToInt (v));
                       },
                       [] (double v) { const int n = roundToInt (v); return n == 0 ? String ("none") : String (n) + " kept loaded"; });
    // saved in the preset: how long its delay / reverb tails ring on after changing to the next preset
    tailsKnob = knob ("This preset's tails", -1.0, (double) ChainEngine::maxSpillSeconds, -1.0,
                      [this] { return (double) engine.getPresetSpillSeconds(); },
                      [this] (double v) { if (roundToInt (v) != engine.getPresetSpillSeconds()) engine.setPresetSpillSeconds (roundToInt (v)); },
                      [] (double v)
                      {
                          const int s = roundToInt (v);
                          return s < 0 ? String ("app setting") : (s == 0 ? String ("cut") : "up to " + String (s) + " s");
                      });

    for (auto* b : { &shareButton, &gaplessButton, &spillButton, &arrangeButton })
    {
        b->setFontSize (16.0f);
        addAndMakeVisible (*b);
    }
    arrangeButton.setToggleState (engine.isAutoArrange(), dontSendNotification);
    arrangeButton.setEnabled (engine.isSharingInstances());
    arrangeButton.onClick = [this]
    {
        engine.setAutoArrange (arrangeButton.getToggleState());
        AppSettings::get().setValue ("autoArrange", arrangeButton.getToggleState());
    };
    spillButton.setToggleState (engine.isSpillover(), dontSendNotification);
    spillButton.onClick = [this]
    {
        engine.setSpillover (spillButton.getToggleState());
        AppSettings::get().setValue ("spillover", spillButton.getToggleState());
    };
    shareButton.setToggleState (engine.isSharingInstances(), dontSendNotification);
    shareButton.onClick = [this]
    {
        engine.setShareInstances (shareButton.getToggleState());
        AppSettings::get().setValue ("shareInstances", shareButton.getToggleState());
        arrangeButton.setEnabled (shareButton.getToggleState());
    };
    gaplessButton.setToggleState (engine.isGapless(), dontSendNotification);
    gaplessButton.onClick = [this]
    {
        engine.setGapless (gaplessButton.getToggleState());
        AppSettings::get().setValue ("gapless", gaplessButton.getToggleState());
        spillButton.setEnabled (gaplessButton.getToggleState());
    };
    spillButton.setEnabled (engine.isGapless());
    startTimerHz (5);
}

void AudioPanel::timerCallback()
{
    for (auto* k : { inGain.get(), path2Gain.get(), refPitch.get(), pan1.get(), pan2.get(), sparesKnob.get(), tailsKnob.get() })
        k->refresh();
    tailsKnob->setEnabled (engine.isGapless() && engine.isSpillover());
}

void AudioPanel::resized()
{
    auto r = getLocalBounds();
    selector.setBounds (r.removeFromLeft (jmin (600, getWidth() / 2)));
    r.removeFromLeft (24);
    r.removeFromTop (28);
    inputMode.setBounds (r.removeFromTop (56).removeFromLeft (420));
    r.removeFromTop (10);
    auto row = r.removeFromTop (64);
    inGain->setBounds (row.removeFromLeft (220));
    path2Gain->setBounds (row.removeFromLeft (240));
    r.removeFromTop (4);
    row = r.removeFromTop (64);
    pan1->setBounds (row.removeFromLeft (220));
    pan2->setBounds (row.removeFromLeft (240));
    r.removeFromTop (4);
    row = r.removeFromTop (64);
    refPitch->setBounds (row.removeFromLeft (220));
    sparesKnob->setBounds (row.removeFromLeft (260));
    r.removeFromTop (10);
    row = r.removeFromTop (56);
    shareButton.setBounds (row.removeFromLeft (230));
    row.removeFromLeft (12);
    gaplessButton.setBounds (row.removeFromLeft (300));
    r.removeFromTop (8);
    row = r.removeFromTop (56);
    arrangeButton.setBounds (row.removeFromLeft (230));
    row.removeFromLeft (12);
    spillButton.setBounds (row.removeFromLeft (300));
    r.removeFromTop (8);
    tailsKnob->setBounds (r.removeFromTop (64).removeFromLeft (300).withX (spillButton.getX()));
}

void AudioPanel::paint (Graphics& g)
{
    auto r = getLocalBounds().withTrimmedLeft (jmin (600, getWidth() / 2) + 24);
    g.setColour (Theme::dim);
    g.setFont (Theme::font (16.0f, true).withExtraKerningFactor (0.05f));
    g.drawText ("GUITAR INPUT (INPUT 1 PATH)", r.removeFromTop (30), Justification::centredLeft);


}
