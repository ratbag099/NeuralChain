#pragma once
#include "Common.h"
#include "UI/Theme.h"

/** Stereo peak meter (-60..0 dB), horizontal or vertical (taller than wide). Red with a short hold on clipping. */
class LevelMeter final : public Component
{
public:
    /** Feed the peak (linear) of each channel since the previous call. */
    void setLevels (float left, float right)
    {
        const float in[2] = { left, right };
        bool changed = false;

        for (int i = 0; i < 2; ++i)
        {
            const float next = jmax (in[i], level[i] * 0.88f);
            changed = changed || std::abs (next - level[i]) > 0.0005f;
            level[i] = next < 0.0005f ? 0.0f : next;

            if (in[i] >= 0.999f)
                clipHold[i] = 45;
            else if (clipHold[i] > 0)
                --clipHold[i];
        }

        if (changed || clipHold[0] > 0 || clipHold[1] > 0)
            repaint();
    }

    void paint (Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        const bool vertical = bounds.getHeight() > bounds.getWidth();

        g.setColour (Colour (0xff0d0d11));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (Theme::outline);
        g.drawRoundedRectangle (bounds.reduced (0.5f), 3.0f, 1.0f);

        bounds.reduce (3.0f, 3.0f);

        for (int i = 0; i < 2; ++i)
        {
            const float db = Decibels::gainToDecibels (level[i], -60.0f);
            const float frac = jlimit (0.0f, 1.0f, jmap (db, -60.0f, 0.0f, 0.0f, 1.0f));   // above 0 dBFS: full, not past the track

            Colour c = db > -3.0f ? Theme::danger : (db > -12.0f ? Theme::warn : Theme::accent);
            if (clipHold[i] > 0)
                c = Theme::danger;

            Rectangle<float> bar;
            if (vertical)
            {
                const float w = (bounds.getWidth() - 2.0f) * 0.5f;
                auto lane = bounds.withWidth (w).translated ((float) i * (w + 2.0f), 0.0f);
                bar = lane.withTrimmedTop (lane.getHeight() * (1.0f - frac));
            }
            else
            {
                const float h = (bounds.getHeight() - 2.0f) * 0.5f;
                auto lane = bounds.withHeight (h).translated (0.0f, (float) i * (h + 2.0f));
                bar = lane.withWidth (lane.getWidth() * frac);
            }

            g.setColour (c);
            g.fillRoundedRectangle (bar, 1.5f);
        }
    }

private:
    float level[2] = { 0.0f, 0.0f };
    int clipHold[2] = { 0, 0 };
};
