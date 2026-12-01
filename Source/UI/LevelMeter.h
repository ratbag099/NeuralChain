#pragma once
#include "Common.h"

/** Small horizontal stereo peak meter (-60..0 dB). Turns red and holds briefly on clipping. */
class LevelMeter final : public Component
{
public:
    /** Feed the peak (linear) of each channel since the previous call. */
    void setLevels (float left, float right)
    {
        const float in[2] = { left, right };

        for (int i = 0; i < 2; ++i)
        {
            level[i] = jmax (in[i], level[i] * 0.88f);

            if (in[i] >= 0.999f)
                clipHold[i] = 45;
            else if (clipHold[i] > 0)
                --clipHold[i];
        }

        repaint();
    }

    void paint (Graphics& g) override
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (findColour (ResizableWindow::backgroundColourId).darker (0.4f));
        g.fillRoundedRectangle (bounds, 3.0f);

        bounds.reduce (2.0f, 2.0f);
        const float barH = (bounds.getHeight() - 2.0f) * 0.5f;

        for (int i = 0; i < 2; ++i)
        {
            auto bar = bounds.withHeight (barH).translated (0.0f, (float) i * (barH + 2.0f));
            const float db = Decibels::gainToDecibels (level[i], -60.0f);
            const float frac = jmap (db, -60.0f, 0.0f, 0.0f, 1.0f);

            Colour c = db > -3.0f ? Colours::orangered : (db > -12.0f ? Colours::gold : Colours::limegreen);
            if (clipHold[i] > 0)
                c = Colours::red;

            g.setColour (c);
            g.fillRect (bar.withWidth (bar.getWidth() * frac));
        }
    }

private:
    float level[2] = { 0.0f, 0.0f };
    int clipHold[2] = { 0, 0 };
};
