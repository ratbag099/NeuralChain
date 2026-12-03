#include "UI/CapturesPanel.h"
#include "Settings/AppSettings.h"

namespace
{
    constexpr int headerH = 40, rowH = 62, gap = 8, maxFiles = 4000;

    String wildcardFor (CapturesPanel::Kind k)   { return k == CapturesPanel::Kind::nam ? "*.nam" : "*.wav;*.aif;*.aiff;*.flac"; }
    String settingFor (CapturesPanel::Kind k)    { return k == CapturesPanel::Kind::nam ? "namFolder" : "irFolder"; }
}

/** A sub-folder title or a file card. */
class CapturesPanel::Row final : public Component
{
public:
    Row (String t, bool header, bool selected = false) : text (std::move (t)), isHeader (header), isSelected (selected) {}

    std::function<void()> onTap;

    void paint (Graphics& g) override
    {
        auto r = getLocalBounds().toFloat();
        if (isHeader)
        {
            drawFittedLine (g, text.toUpperCase(), r.withTrimmedTop (10.0f), Justification::centredLeft,
                            Theme::font (15.0f, true).withExtraKerningFactor (0.1f), Theme::dim);
            return;
        }

        r = r.reduced (0.5f);
        const bool lit = isMouseButtonDown() || isSelected;
        g.setColour (lit ? Theme::accent.withAlpha (0.14f) : Theme::control);
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (lit ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (r, 14.0f, isSelected ? 2.0f : 1.0f);
        drawFittedLine (g, text, r.reduced (18.0f, 0.0f), Justification::centredLeft, Theme::font (19.0f, true), Theme::text);
    }

    void mouseDown (const MouseEvent&) override    { repaint(); }
    void mouseUp (const MouseEvent& e) override
    {
        repaint();
        if (! isHeader && e.mouseWasClicked() && onTap)
            onTap();
    }

    const String text;
    const bool isHeader, isSelected;
};

String CapturesPanel::gearTypeOf (const File& f)
{
    // the metadata sits at the start of the JSON, before the weights: the first 64 KB are enough
    static std::map<String, std::pair<int64, String>> cache;
    const auto key = f.getFullPathName();
    const auto stamp = f.getLastModificationTime().toMilliseconds();
    if (auto it = cache.find (key); it != cache.end() && it->second.first == stamp)
        return it->second.second;

    String gear;
    if (FileInputStream in (f); in.openedOk())
    {
        MemoryBlock head;
        in.readIntoMemoryBlock (head, 65536);
        const auto text = head.toString();
        const int at = text.indexOf ("\"gear_type\"");
        if (at >= 0)
        {
            const auto rest = text.substring (at + 11).fromFirstOccurrenceOf (":", false, false).trimStart();
            if (rest.startsWithChar ('"'))
                gear = rest.substring (1).upToFirstOccurrenceOf ("\"", false, false).toLowerCase().trim();
        }
    }

    cache[key] = { stamp, gear };
    return gear;
}

bool CapturesPanel::fits (const String& gear, Use u)
{
    if (u == Use::any || gear.isEmpty())
        return true;
    const bool amp = gear.contains ("amp") || gear.contains ("preamp") || gear.contains ("cab") || gear.contains ("rig");
    const bool pedal = gear.contains ("pedal") || gear.contains ("studio") || gear.contains ("outboard");
    return u == Use::amp ? amp : (pedal && ! amp);
}

File CapturesPanel::folderFor (Kind k)
{
    const auto saved = AppSettings::get().getValue (settingFor (k), String()).toString();
    if (saved.isNotEmpty() && File (saved).isDirectory())
        return File (saved);

    return File::getSpecialLocation (File::userDocumentsDirectory).getChildFile (k == Kind::nam ? "NAM" : "IRs");
}

void CapturesPanel::setFolder (Kind k, const File& f)
{
    AppSettings::get().setValue (settingFor (k), f.getFullPathName());
}

CapturesPanel::CapturesPanel()
{
    view.setViewedComponent (&holder, false);
    view.setScrollBarsShown (true, false);
    view.setScrollOnDragMode (Viewport::ScrollOnDragMode::all);
    addAndMakeVisible (view);

    search.setTextToShowWhenEmpty ("Search", Theme::faint);
    search.setFont (Theme::font (19.0f));
    search.setIndents (16, 14);
    search.onTextChange = [this] { filter(); };
    addAndMakeVisible (search);

    for (auto* b : { &folderButton, &fileButton, &webButton })
    {
        b->setFontSize (15.0f);
        addAndMakeVisible (*b);
    }

    folderButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> (kind == Kind::nam ? "Folder with NAM captures" : "Folder with cabinet IRs", folderFor (kind));
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [safe = SafePointer<CapturesPanel> (this)] (const FileChooser& fc)
        {
            if (safe == nullptr || fc.getResult() == File())
                return;
            setFolder (safe->kind, fc.getResult());
            safe->rescan();
        });
    };

    fileButton.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> (kind == Kind::nam ? "NAM capture" : "Cabinet IR", folderFor (kind), wildcardFor (kind));
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [safe = SafePointer<CapturesPanel> (this)] (const FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult().existsAsFile() && safe->onPick)
                safe->onPick (fc.getResult());
        });
    };

    // TONE3000 is where most shared NAM captures and IRs live: browse and download them right here
    webButton.setClickingTogglesState (false);
    webButton.onClick = [this] { setOnline (! online); };

    onlinePanel.onPick = [this] (const File& f)
    {
        rescan();          // the download is in the folder now
        if (onPick)
            onPick (f);
    };
    addChildComponent (onlinePanel);
}

void CapturesPanel::setOnline (bool on)
{
    online = on;
    webButton.setToggleState (on, dontSendNotification);
    webButton.setButtonText (on ? "MY FILES" : "TONE3000");
    onlinePanel.setVisible (on);
    view.setVisible (! on);
    search.setVisible (! on);
    if (on)
        onlinePanel.show (kind == Kind::ir, folderFor (kind), (int) use);
    resized();
    repaint();
}

CapturesPanel::~CapturesPanel() = default;

void CapturesPanel::show (Kind k, const File& cur, Use u)
{
    kind = k;
    use = k == Kind::nam ? u : Use::any;
    current = cur;
    search.clear();
    rescan();
    if (online)
        onlinePanel.show (kind == Kind::ir, folderFor (kind), (int) use);
}

void CapturesPanel::rescan()
{
    files.clear();
    unmarked.clear();
    hiddenOther = 0;
    truncated = false;

    const auto folder = folderFor (kind);
    if (folder.isDirectory())
        for (const auto& entry : RangedDirectoryIterator (folder, true, wildcardFor (kind), File::findFiles))
        {
            if (files.size() >= maxFiles)
            {
                truncated = true;
                break;
            }

            const auto f = entry.getFile();
            if (kind == Kind::nam && use != Use::any)
            {
                // only captures that fit this block; unmarked ones are listed last
                const auto gear = gearTypeOf (f);
                if (! fits (gear, use)) { ++hiddenOther; continue; }
                if (gear.isEmpty())
                    unmarked.insert (f);
            }
            files.add (f);
        }

    // marked captures first, then by sub-folder, then by name
    std::sort (files.begin(), files.end(), [this, folder] (const File& a, const File& b)
    {
        const bool ua = unmarked.count (a) > 0, ub = unmarked.count (b) > 0;
        if (ua != ub)
            return ub;
        const auto fa = a.getParentDirectory().getRelativePathFrom (folder), fb = b.getParentDirectory().getRelativePathFrom (folder);
        if (fa != fb)
            return fa.compareNatural (fb) < 0;
        return a.getFileName().compareNatural (b.getFileName()) < 0;
    });

    filter();
}

void CapturesPanel::filter()
{
    const auto query = search.getText().trim();
    const auto folder = folderFor (kind);
    rows.clear();
    String lastFolder = "\x01";

    for (auto& f : files)
    {
        auto sub = f.getParentDirectory() == folder ? String() : f.getParentDirectory().getRelativePathFrom (folder);
        if (unmarked.count (f) > 0)
            sub = "Not marked as amp or pedal in the file";
        if (query.isNotEmpty() && ! (sub + " " + f.getFileNameWithoutExtension()).containsIgnoreCase (query))
            continue;

        if (sub != lastFolder)
        {
            lastFolder = sub;
            holder.addAndMakeVisible (rows.add (new Row (sub.isEmpty() ? folder.getFileName() : sub.replaceCharacter ('\\', '/'), true)));
        }

        auto* row = rows.add (new Row (f.getFileNameWithoutExtension(), false, f == current));
        row->onTap = [this, f] { if (onPick) onPick (f); };
        holder.addAndMakeVisible (row);
    }

    resized();
    repaint();
}

void CapturesPanel::resized()
{
    auto r = getLocalBounds();
    infoArea = r.removeFromTop (48);
    webButton.setBounds (infoArea.removeFromRight (150).withSizeKeepingCentre (150, 48));
    infoArea.removeFromRight (10);
    fileButton.setBounds (infoArea.removeFromRight (150).withSizeKeepingCentre (150, 48));
    infoArea.removeFromRight (10);
    folderButton.setBounds (infoArea.removeFromRight (190).withSizeKeepingCentre (190, 48));
    infoArea.removeFromRight (10);
    search.setBounds (infoArea.removeFromRight (jmin (300, infoArea.getWidth() / 2)).withSizeKeepingCentre (jmin (300, infoArea.getWidth() / 2), 48));
    r.removeFromTop (10);
    view.setBounds (r);
    onlinePanel.setBounds (r);
    layoutRows();
}

void CapturesPanel::layoutRows()
{
    const int w = view.getWidth() - 16;
    const int cols = w > 900 ? 3 : 2;
    const int colW = (w - gap * (cols - 1)) / cols;
    int y = 0, col = 0;

    for (auto* row : rows)
    {
        if (row->isHeader)
        {
            if (col != 0) { y += rowH + gap; col = 0; }
            row->setBounds (0, y, w, headerH);
            y += headerH + 4;
            continue;
        }

        row->setBounds (col * (colW + gap), y, colW, rowH);
        if (++col == cols) { col = 0; y += rowH + gap; }
    }

    if (col != 0)
        y += rowH + gap;

    holder.setSize (jmax (1, w), jmax (1, y));
}

void CapturesPanel::paint (Graphics& g)
{
    const auto folder = folderFor (kind);
    String info = folder.getFullPathName();
    if (! files.isEmpty())
        info << "  (" << files.size() << (truncated ? "+" : "")
             << (kind == Kind::ir ? " IRs" : (use == Use::amp ? " amp captures" : (use == Use::pedal ? " pedal captures" : " captures")))
             << (hiddenOther > 0 ? ", " + String (hiddenOther) + (use == Use::amp ? " pedal" : " amp") + " captures hidden" : String()) << ")";
    drawFittedLine (g, info, infoArea.toFloat().withTrimmedRight (10.0f), Justification::centredLeft, Theme::font (16.0f, true), Theme::dim);

    if (files.isEmpty() && ! online)
    {
        const String text = kind == Kind::nam
            ? "No .nam captures in this folder yet. TONE3000 browses and downloads captures right here, "
              "or CHANGE FOLDER to where yours are. OPEN FILE loads one from anywhere."
            : "No IR files (.wav) in this folder yet. Put your cabinet IRs into it, or CHANGE FOLDER to where they are.";
        g.setColour (Theme::dim);
        g.setFont (Theme::font (19.0f, true));
        g.drawFittedText (text, view.getBounds().withHeight (120), Justification::topLeft, 4, 1.0f);
    }
}
