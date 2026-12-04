#include "UI/BlockPicker.h"
#include "Settings/AppSettings.h"

namespace
{
    const String dot = String (CharPointer_UTF8 (" \xc2\xb7 "));

    String categoryTitle (const String& key)
    {
        if (key == "amp") return "Amp";
        if (key == "cab") return "Cab";
        if (key == "eq")  return "EQ";
        return ModuleTypes::effectTypeTitle (key);
    }

    int categoryOrder (const String& key)
    {
        static const StringArray order { "amp", "cab", "eq", "drive", "boost", "distortion", "fuzz", "compressor", "wah",
                                         "octaver", "pitch", "chorus", "flanger", "phaser", "tremolo", "delay", "reverb",
                                         "volume", "utility" };
        const int i = order.indexOf (key);
        return i >= 0 ? i : 100;
    }
}

//==============================================================================
class BlockPicker::CategoryButton final : public Button
{
public:
    CategoryButton (const Category& c) : Button (c.title), category (c) {}

    void paintButton (Graphics& g, bool over, bool) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const bool sel = getToggleState();
        g.setColour (sel ? Theme::accent.withAlpha (0.12f) : (over ? Theme::control : Theme::sunken.brighter (0.02f)));
        g.fillRoundedRectangle (r, 15.0f);
        g.setColour (sel ? Theme::accent : Theme::divider.brighter (0.15f));
        g.drawRoundedRectangle (r, 15.0f, sel ? 3.0f : 1.0f);

        auto inner = r.reduced (14.0f, 0.0f);
        g.setColour (category.colour);
        g.fillRoundedRectangle (inner.removeFromLeft (15.0f).withSizeKeepingCentre (15.0f, 15.0f), 5.0f);
        inner.removeFromLeft (10.0f);
        drawFittedLine (g, String (category.count), inner.removeFromRight (28.0f), Justification::centredRight, Theme::font (17.0f, true), Theme::dim2);
        drawFittedLine (g, category.title, inner, Justification::centredLeft, Theme::font (19.0f, true), Theme::text);
    }

    Category category;
};

class BlockPicker::Card final : public Component
{
public:
    std::function<void()> onPick;
    ModuleSpec spec;
    String badge, status, title, source;
    bool enabled = true, isCurrent = false;
    Colour badgeColour;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        const float a = enabled ? 1.0f : 0.45f;
        g.setColour (Theme::control);
        g.fillRoundedRectangle (r, 18.0f);
        g.setColour (isCurrent ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r.reduced (isCurrent ? 1.5f : 0.0f), 18.0f, isCurrent ? 3.0f : 1.0f);

        auto inner = r.reduced (18.0f, 14.0f);
        auto top = inner.removeFromTop (30.0f);
        const auto badgeFont = Theme::font (14.0f, true).withExtraKerningFactor (0.08f);
        const float bw = GlyphArrangement::getStringWidth (badgeFont, badge) + 26.0f;
        auto b = top.removeFromLeft (bw);
        g.setColour (badgeColour.withAlpha (0.18f * a));
        g.fillRoundedRectangle (b, 15.0f);
        drawFittedLine (g, badge, b, Justification::centred, badgeFont, badgeColour.brighter (0.4f).withMultipliedAlpha (a));
        drawFittedLine (g, status, top.withTrimmedLeft (10.0f), Justification::centredRight, badgeFont,
                        (enabled ? (status.startsWith ("REPLACES") ? Theme::warn : Theme::accentInk) : Theme::dim));

        inner.removeFromTop (8.0f);
        drawFittedLine (g, title, inner.removeFromTop (28.0f), Justification::centredLeft, Theme::font (23.0f, true), Theme::text.withMultipliedAlpha (a));
        drawFittedLine (g, source, inner.removeFromTop (22.0f), Justification::centredLeft, Theme::font (17.0f), Theme::dim2.withMultipliedAlpha (a));
    }

    void mouseUp (const MouseEvent& e) override
    {
        if (e.mouseWasClicked() && enabled && onPick)
            onPick();
    }
};

//==============================================================================
BlockPicker::BlockPicker (ChainEngine& e, ModuleCatalog& c) : engine (e), catalog (c)
{
    search.setFont (Theme::font (21.0f));
    search.setTextToShowWhenEmpty ("Search: delay, amp, Nolly ...", Theme::faint);
    search.setIndents (14, 0);
    search.setJustification (Justification::centredLeft);
    search.setColour (TextEditor::outlineColourId, Colours::transparentBlack);
    search.setColour (TextEditor::backgroundColourId, Colours::transparentBlack);
    search.onTextChange = [this] { rebuildCards(); };
    addAndMakeVisible (search);

    rigButton.setFontSize (15.0f);
    pasteButton.setFontSize (15.0f);
    pasteButton.setIcon (Icons::plus);
    pasteButton.onClick = [this]
    {
        const auto target = cell;
        if (onClose) onClose();
        if (onPaste) onPaste (target);
    };
    addChildComponent (pasteButton);
    rigButton.setToggleState ((bool) AppSettings::get().getValue ("addRigWithAmp", true), dontSendNotification);
    rigButton.onClick = [this] { AppSettings::get().setValue ("addRigWithAmp", rigButton.getToggleState()); };
    addChildComponent (rigButton);

    closeButton.setIcon (Icons::close);
    closeButton.setCornerRadius (16.0f);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);

    cardView.setViewedComponent (&cardHolder, false);
    cardView.setScrollBarsShown (true, false);
    cardView.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (cardView);
}

BlockPicker::~BlockPicker() = default;

String BlockPicker::defaultCategory() const
{
    if (current != nullptr)
        return Blocks::typeKey (current->getSpec());

    // what fits this slot: before / after the row's amp
    int ampCol = -1;
    bool hasCab = false, hasEq = false;
    for (int c = 0; c < ChainEngine::numCols; ++c)
        if (auto* s = engine.getAt ({ cell.path, cell.row, c }))
        {
            if (s->getSpec().role == ModuleRole::amp) ampCol = c;
            if (s->getSpec().role == ModuleRole::cab) hasCab = true;
            if (s->getSpec().role == ModuleRole::eq)  hasEq = true;
        }

    StringArray wanted;
    if (ampCol < 0 && cell.row == 0)       wanted = { "amp" };
    else if (ampCol >= 0 && cell.col < ampCol) wanted = { "drive", "compressor", "boost" };
    else if (! hasCab && cell.row == 0)    wanted = { "cab" };
    else if (! hasEq && cell.row == 0)     wanted = { "eq" };
    else                                   wanted = { "delay", "reverb", "chorus" };

    for (auto& w : wanted)
        for (auto& c : categories)
            if (c.key == w)
                return w;

    return categories.empty() ? String() : categories.front().key;
}

void BlockPicker::show (CellPos c, SlotProcessor* cur)
{
    cell = c;
    current = cur;
    search.clear();

    const auto paste = getPasteName ? getPasteName() : String();
    pasteButton.setVisible (paste.isNotEmpty());
    pasteButton.setButtonText ("PASTE " + paste.toUpperCase());

    all.clear();
    for (auto role : { ModuleRole::amp, ModuleRole::cab, ModuleRole::eq, ModuleRole::pre, ModuleRole::post })
        for (auto& e : catalog.forRole (role))
            if (! e.hidden)
                all.push_back (e);

    std::map<String, Category> cats;
    for (auto& e : all)
    {
        const auto key = Blocks::typeKey (e.spec);
        auto& cat = cats[key];
        cat.key = key;
        cat.title = categoryTitle (key);
        cat.colour = ModuleTypes::effectColour (key);
        ++cat.count;
    }

    categories.clear();
    for (auto& [k, v] : cats)
        categories.push_back (v);
    std::sort (categories.begin(), categories.end(), [] (auto& a, auto& b)
    {
        const int oa = categoryOrder (a.key), ob = categoryOrder (b.key);
        return oa != ob ? oa < ob : a.title < b.title;
    });

    categoryButtons.clear();
    for (auto& cat : categories)
    {
        auto* b = categoryButtons.add (new CategoryButton (cat));
        b->onClick = [this, key = cat.key] { search.clear(); selectCategory (key); };
        addAndMakeVisible (b);
    }

    selectCategory (defaultCategory());
    resized();
}

void BlockPicker::selectCategory (const String& key)
{
    selectedKey = key;
    rigButton.setVisible (key == "amp");
    for (auto* b : categoryButtons)
        b->setToggleState (b->category.key == key, dontSendNotification);
    rebuildCards();
}

void BlockPicker::rebuildCards()
{
    cards.clear();
    notice = {};
    const auto query = search.getText().trim();

    for (auto& e : all)
    {
        const auto key = Blocks::typeKey (e.spec);
        if (query.isEmpty() ? key != selectedKey
                            : ! (e.spec.title() + " " + e.spec.plugin.name + " " + categoryTitle (key)).containsIgnoreCase (query))
            continue;

        auto* card = cards.add (new Card());
        card->spec = e.spec;
        card->title = e.spec.title();
        if (e.spec.role == ModuleRole::amp && e.variants.size() > 0)
            card->title = e.variants.joinIntoString (dot);
        card->source = e.spec.plugin.name;

        switch (e.spec.role)
        {
            case ModuleRole::pre:  card->badge = "PRE FX";  card->badgeColour = Colour (0xff5b8def); break;
            case ModuleRole::post: card->badge = "POST FX"; card->badgeColour = Theme::accent; break;
            default:               card->badge = ModuleTypes::roleTitle (e.spec.role).toUpperCase(); card->badgeColour = ModuleTypes::effectColour (key); break;
        }

        card->isCurrent = current != nullptr && current->getSpec().sameSource (e.spec);
        const auto error = engine.canPlace (e.spec, cell);
        card->enabled = error.isEmpty() && ! card->isCurrent;

        if (card->isCurrent)
            card->status = "IN THIS SLOT";
        else if (error.isNotEmpty())
            card->status = error.toUpperCase();
        else if (auto* other = engine.wouldReplace (e.spec, cell))
        {
            card->status = "REPLACES " + other->getSpec().title().toUpperCase();
            notice = "One " + categoryTitle (key).toLowerCase() + " per " + (ModuleTypes::isPedal (e.spec.role) ? "section" : "row")
                   + ": picking one replaces " + other->getSpec().title() + " (" + other->getSpec().sourceName() + ").";
        }

        const auto spec = e.spec;
        card->onPick = [this, spec]
        {
            // a built-in block opens the capture / IR browser once it is in place
            std::function<void (SlotProcessor*)> then;
            if (spec.isNativeFile())
                then = [safe = SafePointer<BlockPicker> (this)] (SlotProcessor* p)
                {
                    if (safe != nullptr && p != nullptr && safe->onNativePlaced)
                        safe->onNativePlaced (p);
                };

            if (spec.role == ModuleRole::amp && rigButton.getToggleState())
            {
                // amp + cab + EQ of the same plugin, linked: like loading the whole plugin (NAM amp: + IR cab)
                std::optional<ModuleSpec> cab, eq;
                for (auto& c : all)
                {
                    const bool samePlugin = c.spec.plugin.fileOrIdentifier == spec.plugin.fileOrIdentifier;
                    const bool irForNam = spec.isNative() && c.spec.isNative() && c.spec.role == ModuleRole::cab;
                    if (samePlugin || irForNam)
                    {
                        if (c.spec.role == ModuleRole::cab && ! cab) cab = c.spec;
                        if (c.spec.role == ModuleRole::eq && ! eq)   eq = c.spec;
                    }
                }
                engine.placeRig (spec, cab, eq, cell, then);
            }
            else
            {
                engine.placeModule (spec, cell, then);
            }
            if (onClose) onClose();
        };
        cardHolder.addAndMakeVisible (card);
    }

    // A to Z by name (then plugin), the usable ones first
    std::stable_sort (cards.begin(), cards.end(), [] (Card* a, Card* b)
    {
        if (a->enabled != b->enabled)
            return a->enabled;
        if (const int t = a->title.compareNatural (b->title); t != 0)
            return t < 0;
        return a->source.compareNatural (b->source) < 0;
    });
    resized();
    repaint();
}

void BlockPicker::resized()
{
    auto r = getLocalBounds();
    headerArea = r.removeFromTop (100);
    {
        auto h = headerArea.reduced (20, 0);
        closeButton.setBounds (h.removeFromRight (62).withSizeKeepingCentre (62, 62));
        h.removeFromRight (14);
        search.setBounds (h.removeFromRight (420).withSizeKeepingCentre (420, 62));
        h.removeFromRight (14);
        rigButton.setBounds (h.removeFromRight (240).withSizeKeepingCentre (240, 56));
        h.removeFromRight (14);
        pasteButton.setBounds (h.removeFromRight (280).withSizeKeepingCentre (280, 56));
    }

    auto nav = r.removeFromLeft (390).reduced (20, 18).withTrimmedRight (-6);
    const int bw = (nav.getWidth() - 10) / 2;
    const int rows = jmax (1, (categoryButtons.size() + 1) / 2);
    const int step = jlimit (48, 64, nav.getHeight() / rows);   // more categories: shorter buttons, all in view
    for (int i = 0; i < categoryButtons.size(); ++i)
        categoryButtons[i]->setBounds (nav.getX() + (i % 2) * (bw + 10), nav.getY() + (i / 2) * step, bw, step - 8);

    auto right = r.reduced (22, 18);
    sectionArea = right.removeFromTop (52);
    right.removeFromTop (10);
    if (notice.isNotEmpty())
    {
        noticeArea = right.removeFromTop (52);
        right.removeFromTop (12);
    }
    else
    {
        noticeArea = {};
    }

    cardView.setBounds (right);
    const int cw = (right.getWidth() - 14 - 12) / 2;
    for (int i = 0; i < cards.size(); ++i)
        cards[i]->setBounds ((i % 2) * (cw + 14), (i / 2) * 142, cw, 128);
    cardHolder.setSize (right.getWidth() - 12, jmax (1, (cards.size() + 1) / 2) * 142);
}

void BlockPicker::paint (Graphics& g)
{
    g.fillAll (Theme::bg);
    g.setColour (Theme::panel);
    g.fillRect (headerArea);
    g.setColour (Theme::divider);
    g.fillRect (headerArea.removeFromBottom (1));
    g.fillRect (390, headerArea.getBottom() + 1, 1, getHeight());

    // header
    auto h = getLocalBounds().removeFromTop (100).reduced (20, 0).toFloat();
    h.setRight ((float) (rigButton.isVisible() ? rigButton.getX() : search.getX()) - 20.0f);
    String where = cell.path == 1 ? "INPUT 2" : "INPUT 1";
    where << dot << (cell.row == 0 ? "MAIN ROW" : "PARALLEL LANE") << dot << "SLOT " << (cell.col + 1);
    drawFittedLine (g, where, h.withHeight (24.0f).withY (h.getCentreY() - 32.0f), Justification::centredLeft,
                    Theme::font (16.0f, true).withExtraKerningFactor (0.12f), Theme::dim);
    drawFittedLine (g, current != nullptr ? "Swap " + current->getSpec().title() : String ("Add a block"),
                    h.withHeight (46.0f).withY (h.getCentreY() - 8.0f), Justification::centredLeft, Theme::display (40.0f), Theme::text);

    // search box frame
    auto sb = search.getBounds().toFloat();
    g.setColour (Theme::control);
    g.fillRoundedRectangle (sb, 16.0f);
    g.setColour (search.hasKeyboardFocus (true) ? Theme::accent : Theme::outline);
    g.drawRoundedRectangle (sb.reduced (0.5f), 16.0f, 1.0f);

    // section title
    auto s = sectionArea.toFloat();
    if (search.getText().trim().isNotEmpty())
    {
        drawFittedLine (g, "Results for \"" + search.getText().trim() + "\"", s, Justification::centredLeft, Theme::display (30.0f), Theme::text);
    }
    else
    {
        for (auto& c : categories)
            if (c.key == selectedKey)
            {
                g.setColour (c.colour);
                auto tile = s.removeFromLeft (52.0f);
                g.fillRoundedRectangle (tile, 15.0f);
                Icons::draw (g, Icons::forType (c.key), tile.reduced (11.0f), Colour (0xff0b0c0f), 2.2f);
                s.removeFromLeft (14.0f);
                const auto f = Theme::display (32.0f);
                drawFittedLine (g, c.title, s, Justification::centredLeft, f, Theme::text);
                s.removeFromLeft (GlyphArrangement::getStringWidth (f, c.title) + 16.0f);

                StringArray plugins;
                for (auto& e : all)
                    if (Blocks::typeKey (e.spec) == c.key)
                        plugins.addIfNotAlreadyThere (e.spec.plugin.name);
                drawFittedLine (g, String (c.count) + " from " + String (plugins.size()) + (plugins.size() == 1 ? " plugin" : " plugins"),
                                s, Justification::centredLeft, Theme::font (18.0f), Theme::dim2);
            }
    }

    if (! noticeArea.isEmpty())
    {
        auto n = noticeArea.toFloat();
        g.setColour (Theme::warn.withAlpha (0.10f));
        g.fillRoundedRectangle (n, 15.0f);
        g.setColour (Theme::warn.withAlpha (0.45f));
        g.drawRoundedRectangle (n.reduced (0.5f), 15.0f, 1.0f);
        drawFittedLine (g, notice, n.reduced (18.0f, 0.0f), Justification::centredLeft, Theme::font (18.0f), Theme::warn.brighter (0.3f));
    }

    if (cards.isEmpty())
        drawFittedLine (g, catalog.isEmpty() ? "No Neural DSP modules yet - the plugin scan is still running (PLUGINS)"
                                             : "Nothing found",
                        cardView.getBounds().toFloat().withHeight (80.0f), Justification::centred, Theme::font (20.0f, true), Theme::dim);
}
