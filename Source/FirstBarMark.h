#pragma once

#include <juce_graphics/juce_graphics.h>

namespace firstbar
{
    inline void drawMark (juce::Graphics& g, juce::Rectangle<float> area)
    {
        const auto scale = juce::jmin (area.getWidth() / 24.0f, area.getHeight() / 20.0f);
        const auto origin = area.getCentre() - juce::Point<float> (12.0f, 10.0f) * scale;
        const auto rect = [=] (float x, float y, float w, float h)
        {
            return juce::Rectangle<float> (origin.x + x * scale, origin.y + y * scale, w * scale, h * scale);
        };

        g.setColour (juce::Colour (0xffffa81f));
        g.fillRect (rect (0.0f, 0.0f, 6.0f, 2.4f));
        g.fillRect (rect (2.0f, 2.4f, 2.3f, 17.6f));
        g.setColour (juce::Colour (0xfffaf7f1));
        g.fillRect (rect (6.1f, 4.7f, 9.9f, 2.6f));
        g.fillRect (rect (6.1f, 9.8f, 17.9f, 2.6f));
        g.fillRect (rect (6.1f, 15.0f, 12.5f, 2.6f));
    }

    inline juce::Image windowIcon()
    {
        juce::Image image (juce::Image::ARGB, 64, 64, true);
        juce::Graphics g (image);
        g.setColour (juce::Colour (0xff171b20));
        g.fillRoundedRectangle (1.0f, 1.0f, 62.0f, 62.0f, 12.0f);
        drawMark (g, { 11.0f, 12.0f, 42.0f, 40.0f });
        return image;
    }
}
