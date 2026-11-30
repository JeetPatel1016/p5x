// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "ui/PanelKeyboard.h"
#include "PluginProcessor.h"
#include "ui/LookAndFeelP5X.h"

namespace p5x::ui
{
namespace
{
bool isBlackNote (int note)
{
    const int pc = note % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

constexpr float kWheelTravelPixels = 120.0f; // drag distance for the full range
} // namespace

//==================================================================================================
PanelKeyboard::PanelKeyboard (P5XAudioProcessor& p, const PanelImages& i, juce::Rectangle<float> area)
    : processor (p), images (i)
{
    setTitle ("Keyboard");
    setBounds (area.getSmallestIntegerContainer());
    const auto origin = getPosition().toFloat();
    const auto& layout = PanelLayout::get();

    std::vector<int> whiteNotes, blackNotes;

    for (int note = kLowestNote; note <= kLowestNote + 60; ++note)
        (isBlackNote (note) ? blackNotes : whiteNotes).push_back (note);

    jassert (whiteNotes.size() == layout.whiteKeys.size() && blackNotes.size() == layout.blackKeys.size());

    for (size_t k = 0; k < juce::jmin (whiteNotes.size(), layout.whiteKeys.size()); ++k)
        keys.push_back ({ whiteNotes[k], false, layout.whiteKeys[k] - origin });

    for (size_t k = 0; k < juce::jmin (blackNotes.size(), layout.blackKeys.size()); ++k)
        keys.push_back ({ blackNotes[k], true, layout.blackKeys[k] - origin });
}

PanelKeyboard::~PanelKeyboard()
{
    release();
}

void PanelKeyboard::paint (juce::Graphics& g)
{
    for (const auto& key : keys)
    {
        const bool down = key.note == mouseNote || processor.isNoteShownDown (key.note);
        (key.black ? images.keyBlack : images.keyWhite).draw (g, down ? 1 : 0, key.bounds);

        if (down)
        {
            // Held-key tint (08-ui.md § Components), kept inside the key's top surface.
            juce::Graphics::ScopedSaveState state (g); // the tint's alpha mustn't carry over to the next key
            g.setColour (colours::accent.withAlpha (key.black ? 0.35f : 0.28f));
            g.fillRoundedRectangle (key.bounds.reduced (key.black ? 1.5f : 1.0f, 1.0f), 2.0f);
        }
    }
}

int PanelKeyboard::noteAt (juce::Point<float> local) const
{
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) // black keys sit on top
        if (it->bounds.contains (local))
            return it->note;

    return -1;
}

void PanelKeyboard::press (int note, float yInKey)
{
    if (note == mouseNote)
        return;

    release();

    if (note < 0)
        return;

    // Velocity from where the key is struck: further towards the front = harder.
    const auto& key = *std::find_if (keys.begin(), keys.end(), [note] (const Key& k) { return k.note == note; });
    const float depth = juce::jlimit (0.0f, 1.0f, (yInKey - key.bounds.getY()) / key.bounds.getHeight());
    processor.injectNoteOn (note, juce::jlimit (1, 127, juce::roundToInt (30.0f + 97.0f * depth)));
    mouseNote = note;
    repaint();
}

void PanelKeyboard::release()
{
    if (mouseNote >= 0)
    {
        processor.injectNoteOff (mouseNote);
        mouseNote = -1;
        repaint();
    }
}

void PanelKeyboard::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        press (noteAt (e.position), e.position.y);
}

void PanelKeyboard::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        press (noteAt (e.position), e.position.y); // glissando
}

void PanelKeyboard::mouseUp (const juce::MouseEvent&)
{
    release();
}

void PanelKeyboard::tick()
{
    std::array<uint64_t, 2> held {};

    for (int note = 0; note < 128; ++note)
        if (processor.isNoteShownDown (note))
            held[(size_t) (note >> 6)] |= 1ull << (note & 63);

    if (held != lastHeld)
    {
        lastHeld = held;
        repaint();
    }
}

//==================================================================================================
PanelWheel::PanelWheel (P5XAudioProcessor& p, const Filmstrip& s, bool isPitch)
    : processor (p), strip (s), pitch (isPitch)
{
    setTitle (pitch ? "Pitch wheel" : "Mod wheel");
}

void PanelWheel::paint (juce::Graphics& g)
{
    // Pitch frames run full down → full up; mod frames 0 → max (13-art-pipeline.md).
    const float normalised = pitch ? (value + 1.0f) * 0.5f : value;
    strip.draw (g, Filmstrip::frameForValue (normalised, strip.frames), getLocalBounds().toFloat());
}

void PanelWheel::setValue (float newValue)
{
    newValue = juce::jlimit (pitch ? -1.0f : 0.0f, 1.0f, newValue);

    if (juce::approximatelyEqual (newValue, value))
        return;

    value = newValue;
    const int channel = juce::jmax (1, processor.getMidiChannel());

    if (pitch)
        processor.injectMidi (juce::MidiMessage::pitchWheel (channel, juce::jlimit (0, 16383, 8192 + juce::roundToInt (value * 8191.0f))));
    else
        processor.injectMidi (juce::MidiMessage::controllerEvent (channel, 1, juce::roundToInt (value * 127.0f)));

    repaint();
}

void PanelWheel::mouseDown (const juce::MouseEvent& e)
{
    lastY = e.position.y;
    dragging = true;
}

void PanelWheel::tick()
{
    // Follow the wheels from every source (KeyLab, host) when the mouse isn't holding this one.
    if (dragging)
        return;

    const float v = pitch ? processor.getPitchWheelPosition() : processor.getModWheelPosition();
    const float n = pitch ? (v + 1.0f) * 0.5f : v;
    const float shown = pitch ? (value + 1.0f) * 0.5f : value;

    if (Filmstrip::frameForValue (n, strip.frames) != Filmstrip::frameForValue (shown, strip.frames))
        repaint();

    value = v;
}

void PanelWheel::mouseDrag (const juce::MouseEvent& e)
{
    const float dy = lastY - e.position.y; // pushing up raises the wheel
    lastY = e.position.y;
    setValue (value + dy / kWheelTravelPixels * (pitch ? 2.0f : 1.0f));
}

void PanelWheel::mouseUp (const juce::MouseEvent&)
{
    dragging = false;

    if (pitch)
        setValue (0.0f); // springs back
}

std::unique_ptr<juce::AccessibilityHandler> PanelWheel::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::slider);
}
} // namespace p5x::ui
