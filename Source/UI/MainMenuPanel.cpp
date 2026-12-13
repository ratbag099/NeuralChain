#include "UI/MainMenuPanel.h"

MainMenuPanel::MainMenuPanel()
{
    closeButton.setFontSize (18.0f);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);
}

void MainMenuPanel::setColumns (std::vector<Column> c)
{
    columns = std::move (c);
    repaint();
}

void MainMenuPanel::resized()
{
    closeButton.setBounds (getWidth() - 14 - 130, 10, 130, 56);
}

std::vector<MainMenuPanel::Placed> MainMenuPanel::layout() const
{
    std::vector<Placed> out;
    if (columns.empty())
        return out;

    constexpr int sidePad = 20, colGap = 16, top = 76, headerH = 34;
    const int n = (int) columns.size();
    const int colW = (getWidth() - 2 * sidePad - colGap * (n - 1)) / n;

    for (int c = 0; c < n; ++c)
    {
        const int x = sidePad + c * (colW + colGap);
        int y = top + headerH;
        const auto& items = columns[(size_t) c].items;

        // a column that would run past the bottom gets shorter rows (never below 42), so nothing is cut off
        int rows = 0, fixedH = 0;
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (items[i].isHeader)
            {
                fixedH += (i > 0 ? captionGap : 0) + 30;
                continue;
            }
            if (items[i].half && i + 1 < items.size() && items[i + 1].half && ! items[i + 1].isHeader)
                ++i;
            ++rows;
            fixedH += rowGap;
        }
        const int room = getHeight() - 14 - y - fixedH;
        const int rowH = rows > 0 ? jlimit (42, MainMenuPanel::rowHeight, room / rows) : MainMenuPanel::rowHeight;

        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto& it = items[i];
            if (it.isHeader)
            {
                // a group caption: below the first group a divider line and some air above it
                if (i > 0)
                    y += captionGap;
                out.push_back ({ { x, y + 4, colW, 24 }, &it });
                y += 30;
            }
            else if (it.half)
            {
                // pair with the next half item when there is one
                const bool pairNext = i + 1 < items.size() && items[i + 1].half && ! items[i + 1].isHeader;
                const int w = pairNext ? (colW - rowGap) / 2 : colW;
                out.push_back ({ { x, y, w, rowH }, &it });
                if (pairNext)
                {
                    out.push_back ({ { x + w + rowGap, y, colW - w - rowGap, rowH }, &items[i + 1] });
                    ++i;
                }
                y += rowH + rowGap;
            }
            else
            {
                out.push_back ({ { x, y, colW, rowH }, &it });
                y += rowH + rowGap;
            }
        }
    }
    return out;
}

const MainMenuPanel::Placed* MainMenuPanel::hit (Point<int> p, const std::vector<Placed>& placed) const
{
    for (auto& pl : placed)
        if (pl.item != nullptr && ! pl.item->isHeader && pl.area.contains (p))
            return &pl;
    return nullptr;
}

void MainMenuPanel::paint (Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillRoundedRectangle (r.translated (0.0f, -3.0f), 20.0f);
    g.setColour (Theme::panel);
    g.fillRoundedRectangle (r, 20.0f);
    g.setColour (Theme::outline.brighter (0.2f));
    g.drawRoundedRectangle (r.reduced (0.5f), 20.0f, 1.0f);

    drawFittedLine (g, "MENU", { 24.0f, 12.0f, 400.0f, 52.0f }, Justification::centredLeft, Theme::font (24.0f, true), Theme::text);

    constexpr int sidePad = 20, colGap = 16, top = 76;
    const int n = (int) columns.size();
    if (n == 0)
        return;
    const int colW = (getWidth() - 2 * sidePad - colGap * (n - 1)) / n;
    for (int c = 0; c < n; ++c)
        drawFittedLine (g, columns[(size_t) c].header, Rectangle<float> ((float) (sidePad + c * (colW + colGap)) + 4.0f, (float) top, (float) colW, 30.0f),
                        Justification::centredLeft, Theme::font (15.0f, true).withExtraKerningFactor (0.14f), Theme::dim);

    for (auto& pl : layout())
    {
        const auto& it = *pl.item;
        const auto a = pl.area.toFloat();

        if (it.isHeader)
        {
            if (a.getY() > (float) (top + 34 + 4))   // not the first item of its column: a divider above the group
            {
                g.setColour (Theme::outline);
                g.fillRect (a.getX(), a.getY() - (float) captionGap * 0.5f - 2.0f, a.getWidth(), 1.0f);
            }
            drawFittedLine (g, it.text, a.withTrimmedLeft (4.0f), Justification::centredLeft,
                            Theme::font (14.0f, true).withExtraKerningFactor (0.14f), Theme::accent.withAlpha (0.85f));
            continue;
        }

        const bool down = pressedId == it.id;
        g.setColour (down ? Theme::control.brighter (0.12f) : Theme::control);
        g.fillRoundedRectangle (a, 14.0f);
        g.setColour (it.accentOutline ? Theme::accent : Theme::outline);
        g.drawRoundedRectangle (a.reduced (0.5f), 14.0f, it.accentOutline ? 2.0f : 1.0f);

        const auto ink = it.enabled ? Theme::text : Theme::faint;
        if (it.half)
        {
            drawFittedLine (g, it.text, a.reduced (10.0f, 0.0f), Justification::centred,
                            Theme::font (18.0f, true).withExtraKerningFactor (0.03f), ink);
            continue;
        }

        auto inner = a.reduced (18.0f, 0.0f);
        if (it.isOn)
        {
            const bool on = it.isOn();
            auto sw = inner.removeFromRight (58.0f).withSizeKeepingCentre (58.0f, 32.0f);
            g.setColour (on ? Theme::accent : Theme::track);
            g.fillRoundedRectangle (sw, 16.0f);
            g.setColour (on ? Theme::onAccent : Theme::dim);
            g.fillEllipse (Rectangle<float> (24.0f, 24.0f).withCentre ({ on ? sw.getRight() - 16.0f : sw.getX() + 16.0f, sw.getCentreY() }));
            inner.removeFromRight (10.0f);
        }
        else if (it.hint.isNotEmpty())
        {
            const auto hintFont = Theme::font (14.0f, true).withExtraKerningFactor (0.06f);
            const float hw = jmin (140.0f, GlyphArrangement::getStringWidth (hintFont, it.hint) + 4.0f);
            drawFittedLine (g, it.hint, inner.removeFromRight (hw), Justification::centredRight, hintFont, Theme::faint);
        }
        drawFittedLine (g, it.text, inner, Justification::centredLeft, Theme::font (19.0f, true), ink);
    }
}

void MainMenuPanel::mouseDown (const MouseEvent& e)
{
    const auto placed = layout();
    if (auto* h = hit (e.getPosition(), placed); h != nullptr && h->item->enabled)
        pressedId = h->item->id;
    else
        pressedId = -1;
    repaint();
}

void MainMenuPanel::mouseUp (const MouseEvent& e)
{
    const int pressed = pressedId;
    pressedId = -1;
    repaint();

    if (! e.mouseWasClicked() || pressed < 0)
        return;

    const auto placed = layout();
    auto* h = hit (e.getPosition(), placed);
    if (h == nullptr || h->item->id != pressed || ! h->item->enabled)
        return;

    if (h->item->isOn)
    {
        if (onToggle)
            onToggle (pressed);
        // the owner changes a setting; read the state again a moment later
        Timer::callAfterDelay (60, [safe = SafePointer<MainMenuPanel> (this)] { if (safe != nullptr) safe->repaint(); });
        repaint();
        return;
    }

    auto pick = onPick;
    if (onClose)
        onClose();
    if (pick)
        pick (pressed);
}
