#include "UI/GatePanel.h"

GateTransposePanel::GateTransposePanel (ChainEngine& e) : engine (e)
{
    auto makeKnob = [this] (const String& n, double min, double max, double def, double interval, Colour c,
                            std::function<double()> get, std::function<void (double)> set, std::function<String (double)> text)
    {
        KnobComponent::Config cfg;
        cfg.name = n;
        cfg.min = min; cfg.max = max; cfg.defaultValue = def; cfg.interval = interval;
        cfg.get = std::move (get);
        cfg.set = set;
        cfg.commit = [this, set] (double v) { set (v); engine.markDirty(); };
        cfg.textFor = std::move (text);
        cfg.ringColour = c;
        cfg.labelRight = true;
        cfg.labelSize = 16.0f;
        cfg.valueSize = 36.0f;
        cfg.labelColour = Theme::dim;
        auto k = std::make_unique<KnobComponent> (cfg);
        addAndMakeVisible (*k);
        return k;
    };

    gateKnob = makeKnob ("Threshold", -96.0, -10.0, -60.0, 0.5, Theme::accent,
                         [this] { return (double) engine.getInput().getGateThresholdDb(); },
                         [this] (double v) { engine.getInput().setGateThresholdDb ((float) v); },
                         [] (double v) { return String (roundToInt (v)) + " dB"; });

    transposeKnob = makeKnob ("Semitones", -12.0, 12.0, 0.0, 1.0, Theme::warn,
                              [this] { return (double) engine.getTranspose(); },
                              [this] (double v) { if (roundToInt (v) != engine.getTranspose()) engine.setTranspose (roundToInt (v)); },
                              [] (double v) { const int s = roundToInt (v); return (s > 0 ? "+" : "") + String (s) + " st"; });

    gateOnButton.setFontSize (18.0f);
    gateOnButton.onClick = [this]
    {
        engine.getInput().setGateEnabled (gateOnButton.getToggleState());
        engine.markDirty();
    };
    gateOnButton.setClickingTogglesState (true);

    for (auto* b : { &gateDown, &gateUp, &transposeDown, &transposeUp })
        b->setFontSize (28.0f);
    transposeReset.setFontSize (18.0f);

    gateDown.onClick = [this] { nudgeGate (-1.0); };
    gateUp.onClick = [this] { nudgeGate (1.0); };
    transposeDown.onClick = [this] { nudgeTranspose (-1); };
    transposeUp.onClick = [this] { nudgeTranspose (1); };
    transposeReset.onClick = [this] { nudgeTranspose (-engine.getTranspose()); };

    for (auto* b : { &gateOnButton, &gateDown, &gateUp, &transposeDown, &transposeUp, &transposeReset })
        addAndMakeVisible (*b);

    refresh();
    startTimerHz (15);
}

GateTransposePanel::~GateTransposePanel() = default;

void GateTransposePanel::refresh()
{
    gateOnButton.setToggleState (engine.getInput().isGateEnabled(), dontSendNotification);
    gateKnob->refresh();
    transposeKnob->refresh();
}

void GateTransposePanel::timerCallback()
{
    if (! isShowing())
        return;
    gateKnob->refresh();
    transposeKnob->refresh();
    const bool on = engine.getInput().isGateEnabled();
    if (gateOnButton.getToggleState() != on)
        gateOnButton.setToggleState (on, dontSendNotification);
}

void GateTransposePanel::nudgeGate (double db)
{
    const float v = jlimit (-96.0f, -10.0f, engine.getInput().getGateThresholdDb() + (float) db);
    engine.getInput().setGateThresholdDb (v);
    engine.markDirty();
    gateKnob->refresh();
}

void GateTransposePanel::nudgeTranspose (int semitones)
{
    const int v = jlimit (-12, 12, engine.getTranspose() + semitones);
    if (v != engine.getTranspose())
        engine.setTranspose (v);
    engine.markDirty();
    transposeKnob->refresh();
}

void GateTransposePanel::resized()
{
    auto r = getLocalBounds().reduced (10, 4);
    const int colW = (r.getWidth() - 60) / 2;
    gateColumn = r.removeFromLeft (colW);
    r.removeFromLeft (60);
    transposeColumn = r;

    auto layoutColumn = [] (Rectangle<int> col, KnobComponent& knob, BarButton& minus, Component& middle, BarButton& plus)
    {
        col.removeFromTop (38);                       // caption
        knob.setBounds (col.removeFromTop (130));
        col.removeFromTop (18);
        auto row = col.removeFromTop (58);
        minus.setBounds (row.removeFromLeft (86));
        plus.setBounds (row.removeFromRight (86));
        row.reduce (10, 0);
        middle.setBounds (row);
    };

    layoutColumn (gateColumn, *gateKnob, gateDown, gateOnButton, gateUp);
    layoutColumn (transposeColumn, *transposeKnob, transposeDown, transposeReset, transposeUp);
}

void GateTransposePanel::paint (Graphics& g)
{
    const auto font = Theme::font (15.0f, true).withExtraKerningFactor (0.14f);
    drawFittedLine (g, "GATE", gateColumn.removeFromTop (34).toFloat().withTrimmedLeft (4.0f), Justification::centredLeft, font, Theme::dim);
    drawFittedLine (g, "TRANSPOSE", transposeColumn.removeFromTop (34).toFloat().withTrimmedLeft (4.0f), Justification::centredLeft, font, Theme::dim);
}
