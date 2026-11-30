// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include "ui/PanelAssets.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

class P5XAudioProcessor;

namespace p5x::ui
{
// A panel control bound to one parameter (08-ui.md § Components): right-click MIDI Learn
// (07-midi.md), the "Name · value · CC n" tooltip, accessible title and value, keyboard focus.
// Each carries the properties "p5x.param" (its parameter ID) and, for a Choice drawn as one button
// per option, "p5x.option", which the layout test walks.
class ParamControl : public juce::Component, public juce::TooltipClient
{
public:
    ParamControl (P5XAudioProcessor& processor, const juce::String& paramId);
    ~ParamControl() override;

    int getParamIndex() const noexcept { return paramIndex; }
    juce::RangedAudioParameter& getParam() const noexcept { return param; }

    // Where the pulsing learn ring goes, in this component's coordinates (08-ui.md § Learn state).
    virtual juce::Path getLearnRing() const = 0;

    juce::String getTooltip() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void focusGained (FocusChangeType) override { repaint(); }
    void focusLost (FocusChangeType) override { repaint(); }

protected:
    // Called with the parameter's real (denormalised) value whenever it changes.
    virtual void parameterChanged (float) { repaint(); }
    virtual void mouseDownForControl (const juce::MouseEvent&) {}
    void drawFocus (juce::Graphics& g) const;

    P5XAudioProcessor& processor;
    juce::RangedAudioParameter& param;
    const int paramIndex;
    std::unique_ptr<juce::ParameterAttachment> attachment;

private:
    void showLearnMenu();
};

//==================================================================================================
// Filmstrip knob: 128 frames over 270°. Vertical drag (200 px = full range, Shift = ×0.1),
// double-click resets, mouse wheel and arrow keys move 1 %.
class ImageKnob final : public ParamControl
{
public:
    ImageKnob (P5XAudioProcessor& processor, const juce::String& paramId, const Filmstrip& strip);

    void paint (juce::Graphics& g) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    bool keyPressed (const juce::KeyPress& key) override;
    juce::Path getLearnRing() const override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    void nudge (float normalisedDelta); // one complete gesture

private:
    void mouseDownForControl (const juce::MouseEvent& e) override;

    const Filmstrip& strip;
    float dragValue = 0.0f; // unsnapped normalised value while dragging
    float lastDragY = 0.0f;
    bool dragging = false;
};

//==================================================================================================
// LED button (6 frames: LED off / on / dim, each up or pressed while the mouse is down).
class ImageButton final : public ParamControl
{
public:
    enum class Mode
    {
        toggle,     // a Bool parameter
        option,     // one option of a Choice drawn as one button per option (radio: LFO shape)
        cycleLed,   // a Choice that cycles; LED off / dim / bright by index (Filter Keyboard)
        cycleCount  // a Choice that cycles; the count is drawn in code beside it (Voices)
    };

    ImageButton (P5XAudioProcessor& processor, const juce::String& paramId, Mode mode, int option, const Filmstrip& strip);

    Mode getMode() const noexcept { return mode; }
    void paint (juce::Graphics& g) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    bool keyPressed (const juce::KeyPress& key) override;
    juce::Path getLearnRing() const override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    void activate(); // what a click does
    juce::String getStateText() const;

private:
    void mouseDownForControl (const juce::MouseEvent& e) override;
    PanelImages::ButtonLed led() const;

    const Filmstrip& strip;
    const Mode mode;
    const int option;
    bool pressed = false;
};

//==================================================================================================
// A panel button with no parameter (preset ◀ / ▶ / Save, Debug): same images, momentary press.
class PanelButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PanelButton (const juce::String& title, const Filmstrip& strip);

    std::function<void()> onClick;
    std::function<bool()> isLit; // LED on (e.g. Debug while the console is open)

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    bool keyPressed (const juce::KeyPress& key) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    const Filmstrip& strip;
    bool pressed = false;
};
} // namespace p5x::ui
