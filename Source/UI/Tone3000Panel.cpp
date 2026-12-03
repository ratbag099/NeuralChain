#include "UI/Tone3000Panel.h"

namespace
{
    const String dot = String (CharPointer_UTF8 (" \xc2\xb7 "));

    String gearTitle (const String& g)
    {
        if (g == "amp-cab" || g == "full-rig") return "FULL RIG";
        if (g == "ir")                         return "IR";
        return g.toUpperCase();
    }

    String compact (int n)
    {
        return n >= 1000 ? String (n / 1000.0, 1) + "k" : String (n);
    }

    String safeName (const String& s)
    {
        auto out = File::createLegalFileName (s).trim().substring (0, 80);
        return out.isEmpty() ? String ("untitled") : out;
    }
}

/** A two-line card: title + details. */
class Tone3000Panel::Row final : public Component
{
public:
    Row (String t, String s) : title (std::move (t)), sub (std::move (s)) {}

    std::function<void()> onTap;
    Image picture;
    bool hasPictureSlot = false;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        const bool lit = isMouseButtonDown();
        g.setColour (lit ? Theme::accent.withAlpha (0.14f) : Theme::control);
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (lit ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r, 14.0f, 1.0f);

        auto text = r.reduced (18.0f, 10.0f);
        if (hasPictureSlot)
        {
            auto pic = r.reduced (8.0f).removeFromLeft (r.getHeight() - 16.0f);
            text = text.withTrimmedLeft (pic.getWidth() - 4.0f);
            Path clip;
            clip.addRoundedRectangle (pic, 10.0f);
            g.saveState();
            g.reduceClipRegion (clip);
            g.setColour (Theme::sunken);
            g.fillRect (pic);
            if (picture.isValid())
                g.drawImage (picture, pic, RectanglePlacement::centred | RectanglePlacement::fillDestination);
            g.restoreState();
        }
        drawFittedLine (g, title, text.removeFromTop (text.getHeight() * 0.55f), Justification::bottomLeft, Theme::font (19.0f, true), Theme::text);
        drawFittedLine (g, sub, text, Justification::topLeft, Theme::font (14.5f, true), Theme::dim);
    }

    void mouseDown (const MouseEvent&) override  { repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        repaint();
        if (e.mouseWasClicked() && onTap)
            onTap();
    }

private:
    const String title, sub;
};

//==============================================================================
Tone3000Panel::Tone3000Panel()
{
    search.setTextToShowWhenEmpty ("Search TONE3000", Theme::faint);
    search.setFont (Theme::font (19.0f));
    search.setIndents (16, 14);
    search.onTextChange = [this] { startTimer (700); };
    search.onReturnKey = [this] { stopTimer(); runSearch (false); };
    addChildComponent (search);

    gear.setFontSize (14.0f);
    gear.onChange = [this] (int i) { query.gear = gearKeys[i]; runSearch (false); };
    addChildComponent (gear);

    arch.setFontSize (14.0f);
    arch.onChange = [this] (int i) { query.architecture = i == 0 ? "2" : "1"; runSearch (false); };
    addChildComponent (arch);

    favButton.onClick = [this] { query.favourites = favButton.getToggleState(); runSearch (false); };

    for (auto* b : { &signInButton, &cancelButton, &signOutButton, &backButton, &moreButton, &catalogButton, &openPageButton, &favButton })
    {
        b->setFontSize (15.0f);
        addChildComponent (*b);
    }
    signInButton.setFontSize (19.0f);
    signInButton.setFilled (true);

    signInButton.onClick = [this]
    {
        status = "Asking TONE3000 for a sign-in code ...";
        repaint();
        Tone3000::get().startSignIn (
            [safe = SafePointer<Tone3000Panel> (this)] (const String& code, const String& url)
            {
                if (safe == nullptr) return;
                safe->userCode = code;
                safe->verifyUrl = url;
                safe->status = {};
                safe->setView (View::code);
                URL (url).launchInDefaultBrowser();
            },
            [safe = SafePointer<Tone3000Panel> (this)] (bool ok, const String& error)
            {
                if (safe == nullptr) return;
                safe->status = ok ? String() : error;
                safe->setView (ok ? View::tones : View::signedOut);
                if (ok)
                    safe->runSearch (false);
            });
    };

    cancelButton.onClick = [this] { Tone3000::get().cancelSignIn(); setView (View::signedOut); };
    signOutButton.onClick = [this] { Tone3000::get().signOut(); tones.clear(); setView (View::signedOut); };
    backButton.onClick = [this] { setView (View::tones); };
    moreButton.onClick = [this] { runSearch (true); };
    catalogButton.onClick = [] { URL (Tone3000::catalogUrl).launchInDefaultBrowser(); };
    openPageButton.onClick = [this] { if (current.url.isNotEmpty()) URL (current.url).launchInDefaultBrowser(); };

    viewport.setViewedComponent (&holder, false);
    viewport.setScrollBarsShown (true, false);
    viewport.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addChildComponent (viewport);
}

Tone3000Panel::~Tone3000Panel()
{
    Tone3000::get().cancelSignIn();
}

void Tone3000Panel::show (bool isIr, const File& f, int blockUse)
{
    const bool kindChanged = isIr != ir || blockUse != use || tones.empty();
    ir = isIr;
    use = blockUse;
    folder = f;
    query.format = ir ? "ir" : "nam";

    // only gear that fits the block: an amp block gets amps and full rigs, a pedal block pedals
    if (kindChanged)
    {
        if (use == 1)      { gear.setItems ({ "AMP + FULL RIG", "AMP", "FULL RIG" });  gearKeys = { "amp_amp-cab", "amp", "amp-cab" }; }
        else if (use == 2) { gear.setItems ({ "PEDAL", "OUTBOARD", "BOTH" });          gearKeys = { "pedal", "outboard", "pedal_outboard" }; }
        else               { gear.setItems ({ "ALL", "AMP", "FULL RIG", "PEDAL", "OUTBOARD" }); gearKeys = { "", "amp", "amp-cab", "pedal", "outboard" }; }
        gear.setSelected (0);
        query.gear = ir ? String() : gearKeys[0];
    }

    if (! Tone3000::get().isSignedIn())
    {
        setView (View::signedOut);
        return;
    }

    if (view != View::models)
        setView (View::tones);
    if (kindChanged)
        runSearch (false);
}

void Tone3000Panel::setView (View v)
{
    view = v;
    const bool list = v == View::tones || v == View::models;

    signInButton.setVisible (v == View::signedOut);
    cancelButton.setVisible (v == View::code);
    search.setVisible (v == View::tones);
    favButton.setVisible (v == View::tones);
    gear.setVisible (v == View::tones && ! ir);
    arch.setVisible (v == View::tones && ! ir);
    backButton.setVisible (v == View::models);
    openPageButton.setVisible (v == View::models);
    signOutButton.setVisible (list);
    catalogButton.setVisible (true);   // always a way to the full catalogue
    viewport.setVisible (list);

    rebuildRows();
    resized();
    repaint();
}

void Tone3000Panel::timerCallback()
{
    stopTimer();
    runSearch (false);
}

void Tone3000Panel::runSearch (bool more)
{
    if (! Tone3000::get().isSignedIn())
        return;

    query.text = search.getText();
    query.page = more ? query.page + 1 : 1;
    busy = true;
    status = more ? "Loading more ..." : (query.favourites ? "Your favourites ..." : (query.text.trim().isEmpty() ? "Trending on TONE3000 ..." : "Searching ..."));
    repaint();

    const int id = ++requestId;
    Tone3000::get().search (query, [safe = SafePointer<Tone3000Panel> (this), id, more] (std::vector<Tone3000::Tone> found, int pages, const String& error)
    {
        if (safe == nullptr || id != safe->requestId)
            return;

        safe->busy = false;
        if (error.isNotEmpty())
        {
            safe->status = error;
            if (error.contains ("expired"))
                safe->setView (View::signedOut);
            safe->repaint();
            return;
        }

        if (! more)
            safe->tones.clear();
        safe->tones.insert (safe->tones.end(), found.begin(), found.end());
        safe->totalPages = pages;
        safe->status = safe->tones.empty() ? "Nothing found." : String();
        if (safe->view == View::tones)
            safe->rebuildRows();
        safe->resized();
        safe->repaint();
    });
}

void Tone3000Panel::openTone (const Tone3000::Tone& t)
{
    current = t;
    models.clear();
    busy = true;
    status = "Loading the models of " + t.title + " ...";
    setView (View::models);

    const int id = ++requestId;
    Tone3000::get().listModels (t.id, ir ? String() : query.architecture,
                                [safe = SafePointer<Tone3000Panel> (this), id] (std::vector<Tone3000::Model> found, const String& error)
    {
        if (safe == nullptr || id != safe->requestId)
            return;
        safe->busy = false;
        safe->models = std::move (found);
        safe->status = error.isNotEmpty() ? error : (safe->models.empty() ? "This tone has no models to download for this format." : String());
        safe->rebuildRows();
        safe->resized();
        safe->repaint();
    });
}

File Tone3000Panel::fileFor (const Tone3000::Model& m) const
{
    const auto name = safeName (m.name.isNotEmpty() ? m.name : current.title);
    return folder.getChildFile ("TONE3000").getChildFile (safeName (current.title + " - " + current.creator))
                 .getChildFile (name + (ir ? ".wav" : ".nam"));
}

void Tone3000Panel::downloadModel (const Tone3000::Model& m)
{
    const auto file = fileFor (m);
    if (file.existsAsFile())   // already downloaded: just load it
    {
        if (onPick) onPick (file);
        return;
    }

    busy = true;
    status = "Downloading " + m.name + " ...";
    repaint();

    Tone3000::get().download (m, file, [safe = SafePointer<Tone3000Panel> (this), file] (bool ok, const String& error)
    {
        if (safe == nullptr)
            return;
        safe->busy = false;
        safe->status = ok ? String() : error;
        safe->repaint();
        if (ok && safe->onPick)
            safe->onPick (file);
    });
}

void Tone3000Panel::rebuildRows()
{
    rows.clear();

    if (view == View::tones)
    {
        for (auto& t : tones)
        {
            String sub = gearTitle (t.gear);
            if (t.format.isNotEmpty()) sub << dot << t.format.toUpperCase();
            sub << dot << "by " << t.creator;
            if (t.models > 0)    sub << dot << t.models << (t.models == 1 ? " model" : " models");
            if (t.downloads > 0) sub << dot << compact (t.downloads) << " downloads";

            auto* row = rows.add (new Row ((t.favourite ? String (CharPointer_UTF8 ("\xe2\x98\x85 ")) : String()) + t.title, sub));
            row->onTap = [this, t] { openTone (t); };
            row->hasPictureSlot = true;
            if (t.imageUrl.isNotEmpty())
            {
                if (auto it = images.find (t.imageUrl); it != images.end())
                    row->picture = it->second;
                else
                {
                    images[t.imageUrl] = Image();   // loading
                    Tone3000::get().fetchImage (t.imageUrl, [safe = SafePointer<Tone3000Panel> (this), url = t.imageUrl] (Image img)
                    {
                        if (safe == nullptr) return;
                        safe->images[url] = img;
                        if (safe->view == View::tones) safe->rebuildRows();
                    });
                }
            }
            holder.addAndMakeVisible (row);
        }
    }
    else if (view == View::models)
    {
        for (auto& m : models)
        {
            String sub;
            if (m.size.isNotEmpty())    sub << m.size;
            if (m.architecture > 0)     sub << (sub.isNotEmpty() ? dot : String()) << "A" << m.architecture;
            sub << (sub.isNotEmpty() ? dot : String()) << (fileFor (m).existsAsFile() ? "downloaded - tap to load" : "tap to download and load");

            auto* row = rows.add (new Row (m.name.isNotEmpty() ? m.name : current.title, sub));
            row->onTap = [this, m] { downloadModel (m); };
            holder.addAndMakeVisible (row);
        }
    }

    moreButton.setVisible (view == View::tones && query.page < totalPages);
    layoutRows();
}

void Tone3000Panel::layoutRows()
{
    const int w = jmax (1, viewport.getWidth() - 16);
    const int cols = w > 900 ? 3 : 2, gap = 8, rowH = 78;
    const int colW = (w - gap * (cols - 1)) / cols;
    int y = 0, col = 0;

    for (auto* row : rows)
    {
        row->setBounds (col * (colW + gap), y, colW, rowH);
        if (++col == cols) { col = 0; y += rowH + gap; }
    }
    if (col != 0)
        y += rowH + gap;

    if (moreButton.isVisible())
    {
        if (moreButton.getParentComponent() != &holder)
            holder.addAndMakeVisible (moreButton);
        moreButton.setBounds (0, y, jmin (260, w), 52);
        y += 60;
    }

    holder.setSize (w, jmax (1, y));
}

void Tone3000Panel::resized()
{
    auto r = getLocalBounds();

    // bottom: the link to the full catalogue (always), who is signed in
    auto bottom = r.removeFromBottom (48);
    catalogButton.setBounds (bottom.removeFromLeft (300));
    signOutButton.setBounds (bottom.removeFromRight (130));
    statusArea = bottom.reduced (14, 0);
    r.removeFromBottom (10);

    headerArea = r.removeFromTop (52);
    auto h = headerArea;
    if (view == View::tones)
    {
        search.setBounds (h.removeFromLeft (jmin (300, h.getWidth() / 4)));
        h.removeFromLeft (10);
        favButton.setBounds (h.removeFromLeft (170));
        h.removeFromLeft (10);
        if (! ir)
        {
            arch.setBounds (h.removeFromRight (120));
            h.removeFromRight (10);
            gear.setBounds (h);
        }
    }
    else if (view == View::models)
    {
        backButton.setBounds (h.removeFromLeft (110));
        openPageButton.setBounds (h.removeFromRight (200));
    }
    r.removeFromTop (10);

    viewport.setBounds (r);
    auto centre = r.withSizeKeepingCentre (jmin (420, r.getWidth()), 64).translated (0, 60);
    signInButton.setBounds (centre);
    cancelButton.setBounds (centre.withSizeKeepingCentre (200, 52).translated (0, 40));
    layoutRows();
}

void Tone3000Panel::paint (Graphics& g)
{
    auto body = viewport.getBounds().toFloat();

    if (view == View::signedOut || view == View::code)
    {
        auto t = body.withTrimmedTop (10.0f);
        drawFittedLine (g, "TONE3000", t.removeFromTop (54.0f), Justification::centred, Theme::font (44.0f, true).withExtraKerningFactor (0.06f), Theme::text);

        if (view == View::signedOut)
        {
            g.setColour (Theme::dim);
            g.setFont (Theme::font (18.0f, true));
            g.drawFittedText ("Browse thousands of NAM captures and cabinet IRs shared on TONE3000, and download them straight onto "
                              "this block. Sign in with your free TONE3000 account: NeuralChain shows a code, you enter it on "
                              "tone3000.com in your browser.",
                              t.removeFromTop (70.0f).reduced (40.0f, 0.0f).toNearestInt(), Justification::centred, 3, 1.0f);
        }
        else
        {
            drawFittedLine (g, "Enter this code at tone3000.com/activate", t.removeFromTop (34.0f), Justification::centred, Theme::font (19.0f, true), Theme::dim);
            drawFittedLine (g, userCode, t.removeFromTop (80.0f), Justification::centred, Theme::font (60.0f, true).withExtraKerningFactor (0.12f), Theme::accentInk);
            drawFittedLine (g, "(the page was opened in your browser - NeuralChain continues by itself once you approve)",
                            t.removeFromTop (28.0f), Justification::centred, Theme::font (15.0f, true), Theme::faint);
        }
    }

    if (view == View::models)
    {
        auto h = headerArea.toFloat().withTrimmedLeft (124.0f).withTrimmedRight (214.0f);
        drawFittedLine (g, current.title, h.removeFromTop (30.0f), Justification::centredLeft, Theme::font (21.0f, true), Theme::text);
        String sub = "by " + current.creator;
        if (current.license.isNotEmpty()) sub << dot << "licence " << current.license.toUpperCase();
        drawFittedLine (g, sub, h, Justification::centredLeft, Theme::font (14.0f, true), Theme::dim);
    }

    String line = status;
    if (line.isEmpty() && Tone3000::get().isSignedIn() && Tone3000::get().getUserName().isNotEmpty())
        line = "Signed in as " + Tone3000::get().getUserName();
    drawFittedLine (g, line, statusArea.toFloat(), Justification::centredLeft, Theme::font (15.0f, true),
                    busy ? Theme::accentInk : (status.isNotEmpty() && ! busy ? Theme::warn : Theme::dim));
}
