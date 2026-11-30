// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <vector>

namespace p5x::ui
{
// The panel's geometry, read from art/layout.json (13-art-pipeline.md § layout.json). All
// coordinates are base pixels (the @1x panel image, 2034 x 1021); y runs downwards.
struct PanelLayout
{
    struct Control
    {
        juce::String id;     // a parameter ID; "lfo_shape#saw" style for a Choice drawn as buttons
        juce::String type;   // knob, knob_alt, button, cycle
        juce::Rectangle<float> bounds; // image rectangle (layout.json gives the centre and size)
    };

    int width = 0, height = 0;
    std::vector<Control> controls;
    std::map<juce::String, juce::Rectangle<float>> areas;
    std::vector<juce::Rectangle<float>> whiteKeys, blackKeys; // left to right
    juce::Rectangle<float> subtitle;                          // the printed subtitle (learn status goes here)

    static const PanelLayout& get(); // parsed once from BinaryData
    static PanelLayout parse (const juce::String& json);
};

// A filmstrip: frames stacked vertically in one image (13-art-pipeline.md § Asset list).
struct Filmstrip
{
    juce::Image image1x, image2x; // image2x is null until the @2x set ships (DECISIONS.md 2026-11-30)
    int frameWidth = 0, frameHeight = 0, frames = 0; // in base pixels

    bool isValid() const { return image1x.isValid() && frames > 0; }

    // Draws frame `index` into `dest` (base pixels), using @2x when the context draws above 1:1.
    void draw (juce::Graphics& g, int index, juce::Rectangle<float> dest) const;

    static int frameForValue (float normalised, int frames) noexcept;
};

// Every rendered image, decoded once from BinaryData (08-ui.md § Tech: never decode in paint()).
// Shared by all open editors through juce::SharedResourcePointer<PanelImages>, and freed with the last.
struct PanelImages
{
    PanelImages();

    Filmstrip panel, knob, knobAlt, button, wheelPitch, wheelMod, keyWhite, keyBlack;

    // Button frames (13-art-pipeline.md): off, on, dim, then the same three pressed.
    enum ButtonLed { ledOff = 0, ledOn = 1, ledDim = 2 };
    static int buttonFrame (ButtonLed led, bool pressed) noexcept { return (int) led + (pressed ? 3 : 0); }
};
} // namespace p5x::ui
