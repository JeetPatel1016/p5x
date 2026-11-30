// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include "ui/PanelAssets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

class P5XAudioProcessor;

namespace p5x::ui
{
// The 61 rendered keys, C2–C7 (MIDI 36–96; 08-ui.md § On-screen keyboard). Clicks go to the processor's
// injection FIFO; keys held from any source (KeyLab, computer keyboard, mouse) show pressed with an
// accent tint. The component covers the keyboard area; key rectangles come from layout.json.
class PanelKeyboard final : public juce::Component
{
public:
    PanelKeyboard (P5XAudioProcessor& processor, const PanelImages& images, juce::Rectangle<float> area);
    ~PanelKeyboard() override;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    void tick(); // 30 Hz: repaints when the held notes change

    int noteAt (juce::Point<float> local) const; // -1 when no key
    static constexpr int kLowestNote = 36;

private:
    struct Key
    {
        int note;
        bool black;
        juce::Rectangle<float> bounds; // local
    };

    void press (int note, float yInKey);
    void release();

    P5XAudioProcessor& processor;
    const PanelImages& images;
    std::vector<Key> keys; // whites first, then blacks (paint order; hit test goes backwards)
    int mouseNote = -1;
    std::array<uint64_t, 2> lastHeld {};
};

// Pitch or mod wheel: 65 frames; vertical drag. The pitch wheel springs back to centre on release.
class PanelWheel final : public juce::Component
{
public:
    PanelWheel (P5XAudioProcessor& processor, const Filmstrip& strip, bool isPitch);

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    float getValue() const noexcept { return value; } // pitch −1…+1, mod 0…1
    void tick(); // 30 Hz: follows the processor's wheel position while not dragged

private:
    void setValue (float newValue);

    P5XAudioProcessor& processor;
    const Filmstrip& strip;
    const bool pitch;
    float value = 0.0f, lastY = 0.0f;
    bool dragging = false;
};
} // namespace p5x::ui
