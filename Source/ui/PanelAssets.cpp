// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "ui/PanelAssets.h"

#include "P5XBinaryData.h"

#include <cmath>

namespace p5x::ui
{
namespace
{
juce::Image loadImage (const char* resourceName)
{
    int size = 0;

    if (const auto* data = P5XBinary::getNamedResource (resourceName, size); data != nullptr && size > 0)
        return juce::ImageCache::getFromMemory (data, size);

    return {};
}

// "panel_png" (@1x) and, when present, "panel_2x_png" (@2x; see 13-art-pipeline.md).
Filmstrip loadStrip (const char* stem, int frameWidth, int frameHeight, int frames)
{
    Filmstrip strip;
    strip.image1x = loadImage ((juce::String (stem) + "_png").toRawUTF8());
    strip.image2x = loadImage ((juce::String (stem) + "_2x_png").toRawUTF8());
    strip.frameWidth = frameWidth;
    strip.frameHeight = frameHeight;
    strip.frames = frames;
    jassert (strip.image1x.getWidth() == frameWidth && strip.image1x.getHeight() == frameHeight * frames);
    return strip;
}

juce::Rectangle<float> rectFrom (const juce::var& v)
{
    return { (float) v["x"], (float) v["y"], (float) v["w"], (float) v["h"] };
}
} // namespace

//==================================================================================================
PanelLayout PanelLayout::parse (const juce::String& json)
{
    PanelLayout layout;
    const auto root = juce::JSON::parse (json);
    layout.width = (int) root["base"]["w"];
    layout.height = (int) root["base"]["h"];

    if (const auto* controls = root["controls"].getArray())
        for (const auto& c : *controls)
        {
            // Controls give their centre; areas, texts and keys give their top-left.
            const float w = (float) c["w"], h = (float) c["h"];
            layout.controls.push_back ({ c["id"].toString(), c["type"].toString(),
                                         { (float) c["x"] - w * 0.5f, (float) c["y"] - h * 0.5f, w, h } });
        }

    if (const auto* areas = root["areas"].getArray())
        for (const auto& a : *areas)
            layout.areas[a["id"].toString()] = rectFrom (a);

    auto readKeys = [] (const juce::var& list, std::vector<juce::Rectangle<float>>& out)
    {
        if (const auto* keys = list.getArray())
            for (const auto& k : *keys)
                out.push_back (rectFrom (k));

        std::sort (out.begin(), out.end(), [] (auto& a, auto& b) { return a.getX() < b.getX(); });
    };

    readKeys (root["keys"]["white"], layout.whiteKeys);
    readKeys (root["keys"]["black"], layout.blackKeys);

    // The subtitle is the multi-line Kode Mono text (the wordmark is the other Kode Mono text).
    if (const auto* texts = root["texts"].getArray())
        for (const auto& t : *texts)
            if (t["font"].toString() == "Kode Mono" && t["text"].toString().containsChar ('\n'))
                layout.subtitle = rectFrom (t);

    return layout;
}

const PanelLayout& PanelLayout::get()
{
    static const PanelLayout layout = []
    {
        int size = 0;
        const auto* data = P5XBinary::getNamedResource ("layout_json", size);
        jassert (data != nullptr);
        return parse (data != nullptr ? juce::String::fromUTF8 (data, size) : juce::String());
    }();
    return layout;
}

//==================================================================================================
void Filmstrip::draw (juce::Graphics& g, int index, juce::Rectangle<float> dest) const
{
    if (! isValid())
        return;

    index = juce::jlimit (0, frames - 1, index);
    const bool use2x = image2x.isValid() && g.getInternalContext().getPhysicalPixelScaleFactor() > 1.0f;
    const auto& image = use2x ? image2x : image1x;
    const int s = use2x ? 2 : 1;
    g.setOpacity (1.0f); // drawImage uses the current colour's alpha

    g.drawImage (image, juce::roundToInt (dest.getX()), juce::roundToInt (dest.getY()),
                 juce::roundToInt (dest.getWidth()), juce::roundToInt (dest.getHeight()),
                 0, index * frameHeight * s, frameWidth * s, frameHeight * s);
}

int Filmstrip::frameForValue (float normalised, int frames) noexcept
{
    // 08-ui.md § Components: frame = round(normalizedValue × (frames − 1)).
    if (! std::isfinite (normalised))
        normalised = 0.0f;

    return juce::jlimit (0, frames - 1, juce::roundToInt (juce::jlimit (0.0f, 1.0f, normalised) * (float) (frames - 1)));
}

//==================================================================================================
PanelImages::PanelImages()
{
    // Sizes and frame counts: 13-art-pipeline.md § Asset list.
    const auto& layout = PanelLayout::get();
    panel = loadStrip ("panel", layout.width, layout.height, 1);
    knob = loadStrip ("knob", 60, 60, 128);
    knobAlt = loadStrip ("knob_alt", 60, 60, 128);
    button = loadStrip ("button", 25, 39, 6);
    wheelPitch = loadStrip ("wheel_pitch", 36, 189, 65);
    wheelMod = loadStrip ("wheel_mod", 36, 189, 65);
    keyWhite = loadStrip ("key_white", 42, 325, 2);
    keyBlack = loadStrip ("key_black", 23, 180, 2);
}
} // namespace p5x::ui
