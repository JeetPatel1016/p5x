// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "ui/PanelControls.h"
#include "PluginProcessor.h"
#include "ui/LookAndFeelP5X.h"

#include <cmath>

namespace p5x::ui
{
namespace
{
const juce::String kDot { juce::CharPointer_UTF8 (" \xc2\xb7 ") };

constexpr float kDragPixelsForFullRange = 200.0f; // 08-ui.md § Components
constexpr float kFineFactor = 0.1f;
constexpr float kStep = 0.01f; // mouse wheel notch and arrow keys

juce::String valueText (const juce::RangedAudioParameter& p)
{
    auto text = p.getCurrentValueAsText();

    if (p.getLabel().isNotEmpty())
        text << " " << p.getLabel();

    return text;
}

// Accessible value: the parameter's text, settable by screen readers.
class ParamValueInterface final : public juce::AccessibilityTextValueInterface
{
public:
    explicit ParamValueInterface (juce::RangedAudioParameter& p) : param (p) {}

    bool isReadOnly() const override { return false; }
    juce::String getCurrentValueAsString() const override { return valueText (param); }

    void setValueAsString (const juce::String& text) override
    {
        param.beginChangeGesture();
        param.setValueNotifyingHost (param.getValueForText (text));
        param.endChangeGesture();
    }

private:
    juce::RangedAudioParameter& param;
};

class ReadOnlyText final : public juce::AccessibilityTextValueInterface
{
public:
    explicit ReadOnlyText (std::function<juce::String()> f) : text (std::move (f)) {}

    bool isReadOnly() const override { return true; }
    juce::String getCurrentValueAsString() const override { return text(); }
    void setValueAsString (const juce::String&) override {}

private:
    std::function<juce::String()> text;
};

bool isActivationKey (const juce::KeyPress& key)
{
    return key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey;
}
} // namespace

//==================================================================================================
ParamControl::ParamControl (P5XAudioProcessor& p, const juce::String& paramId)
    : processor (p),
      param (*p.getParameterByIndex (p.getParameterIndex (paramId))),
      paramIndex (p.getParameterIndex (paramId))
{
    setTitle (param.getName (64)); // accessible title (08-ui.md § Accessibility)
    getProperties().set ("p5x.param", paramId);
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false); // clicks mustn't take keys from the computer keyboard
    setRepaintsOnMouseActivity (false);

    attachment = std::make_unique<juce::ParameterAttachment> (param, [this] (float value) { parameterChanged (value); });
    attachment->sendInitialUpdate();
}

ParamControl::~ParamControl() = default;

juce::String ParamControl::getTooltip()
{
    // "Name · value · CC n" in real units (08-ui.md § Components).
    auto text = param.getName (64) + kDot + valueText (param);

    if (const int cc = processor.getMidiLearn().getCcForParam (paramIndex); cc >= 0)
        text << kDot << "CC " << cc;

    return text;
}

void ParamControl::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        showLearnMenu();
        return;
    }

    mouseDownForControl (e);
}

void ParamControl::drawFocus (juce::Graphics& g) const
{
    if (hasKeyboardFocus (false))
    {
        g.setColour (colours::accent.withAlpha (0.8f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 3.0f, 1.0f);
    }
}

void ParamControl::showLearnMenu()
{
    // 07-midi.md § MIDI Learn: Learn, Remove, Cancel.
    auto& learn = processor.getMidiLearn();
    const int cc = learn.getCcForParam (paramIndex);
    const bool waiting = learn.getWaitingParam() == paramIndex;

    juce::PopupMenu menu;
    menu.addItem (1, "Learn MIDI CC");

    if (cc >= 0)
        menu.addItem (2, "Remove MIDI CC " + juce::String (cc));

    if (waiting)
        menu.addItem (3, "Cancel learn");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safe = juce::Component::SafePointer<ParamControl> (this), cc] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            auto& l = safe->processor.getMidiLearn();
                            const auto id = safe->processor.getInstanceId();
                            const auto name = safe->param.getName (64);

                            switch (result)
                            {
                                case 1:
                                    l.startLearn (safe->paramIndex);
                                    P5X_LOG (Info, Learn, id, "Waiting for CC: %s", name.toRawUTF8());
                                    break;
                                case 2:
                                    l.removeMappingForParam (safe->paramIndex);
                                    P5X_LOG (Info, Learn, id, "Removed CC %d from %s", cc, name.toRawUTF8());
                                    break;
                                case 3:
                                    l.cancelLearn();
                                    P5X_LOG (Info, Learn, id, "Learn cancelled");
                                    break;
                                default:
                                    break;
                            }
                        });
}

//==================================================================================================
ImageKnob::ImageKnob (P5XAudioProcessor& p, const juce::String& paramId, const Filmstrip& s)
    : ParamControl (p, paramId), strip (s)
{
}

void ImageKnob::paint (juce::Graphics& g)
{
    strip.draw (g, Filmstrip::frameForValue (param.getValue(), strip.frames), getLocalBounds().toFloat());

    if (hasKeyboardFocus (false))
    {
        g.setColour (colours::accent.withAlpha (0.8f));
        g.drawEllipse (getLocalBounds().toFloat().reduced (4.0f), 1.0f);
    }
}

void ImageKnob::mouseDownForControl (const juce::MouseEvent& e)
{
    dragging = true;
    dragValue = param.getValue();
    lastDragY = e.position.y;
    attachment->beginGesture();
}

void ImageKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;

    // Incremental, so pressing or releasing Shift mid-drag changes the speed without a jump.
    const float dy = lastDragY - e.position.y;
    lastDragY = e.position.y;
    dragValue = juce::jlimit (0.0f, 1.0f, dragValue + dy / kDragPixelsForFullRange * (e.mods.isShiftDown() ? kFineFactor : 1.0f));
    attachment->setValueAsPartOfGesture (param.convertFrom0to1 (dragValue)); // stepped params snap here
}

void ImageKnob::mouseUp (const juce::MouseEvent&)
{
    if (dragging)
    {
        dragging = false;
        attachment->endGesture();
    }
}

void ImageKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        attachment->setValueAsCompleteGesture (param.convertFrom0to1 (param.getDefaultValue()));
}

void ImageKnob::nudge (float delta)
{
    const float v = juce::jlimit (0.0f, 1.0f, param.getValue() + delta);
    float target = param.convertFrom0to1 (v);

    // Stepped params: make sure a 1 % nudge still moves at least one step.
    if (juce::approximatelyEqual (param.convertTo0to1 (target), param.getValue()) && param.getNormalisableRange().interval > 0.0f)
        target = juce::jlimit (param.getNormalisableRange().start, param.getNormalisableRange().end,
                               param.convertFrom0to1 (param.getValue()) + (delta > 0 ? 1.0f : -1.0f) * param.getNormalisableRange().interval);

    attachment->setValueAsCompleteGesture (target);
}

void ImageKnob::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    const float d = std::abs (wheel.deltaY) > std::abs (wheel.deltaX) ? wheel.deltaY : -wheel.deltaX;

    if (d != 0.0f)
        nudge ((d > 0.0f ? kStep : -kStep) * (wheel.isReversed ? -1.0f : 1.0f));
}

bool ImageKnob::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::rightKey)
        return nudge (kStep), true;

    if (key == juce::KeyPress::downKey || key == juce::KeyPress::leftKey)
        return nudge (-kStep), true;

    return false;
}

juce::Path ImageKnob::getLearnRing() const
{
    // 2 px ring 6 px outside the knob's 36 px skirt (08-ui.md § Learn state).
    juce::Path p;
    const auto c = getLocalBounds().toFloat().getCentre();
    p.addEllipse (juce::Rectangle<float> (48.0f, 48.0f).withCentre (c));
    return p;
}

std::unique_ptr<juce::AccessibilityHandler> ImageKnob::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (
        *this, juce::AccessibilityRole::slider, juce::AccessibilityActions(),
        juce::AccessibilityHandler::Interfaces { std::make_unique<ParamValueInterface> (param) });
}

//==================================================================================================
ImageButton::ImageButton (P5XAudioProcessor& p, const juce::String& paramId, Mode m, int opt, const Filmstrip& s)
    : ParamControl (p, paramId), strip (s), mode (m), option (opt)
{
    if (mode == Mode::option)
    {
        getProperties().set ("p5x.option", option);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&param))
            setTitle (param.getName (64) + ": " + choice->choices[option]);
    }
}

PanelImages::ButtonLed ImageButton::led() const
{
    const int index = juce::roundToInt (param.convertFrom0to1 (param.getValue()));

    switch (mode)
    {
        case Mode::toggle:     return param.getValue() >= 0.5f ? PanelImages::ledOn : PanelImages::ledOff;
        case Mode::option:     return index == option ? PanelImages::ledOn : PanelImages::ledOff;
        case Mode::cycleLed:   return index == 0 ? PanelImages::ledOff : (index == 1 ? PanelImages::ledDim : PanelImages::ledOn);
        case Mode::cycleCount: return PanelImages::ledOff;
    }

    return PanelImages::ledOff;
}

juce::String ImageButton::getStateText() const
{
    switch (mode)
    {
        case Mode::toggle: return param.getValue() >= 0.5f ? "On" : "Off";
        case Mode::option: return led() == PanelImages::ledOn ? "Selected" : "Not selected";
        case Mode::cycleLed:
        case Mode::cycleCount: return param.getCurrentValueAsText();
    }

    return {};
}

void ImageButton::paint (juce::Graphics& g)
{
    strip.draw (g, PanelImages::buttonFrame (led(), pressed), getLocalBounds().toFloat());
    drawFocus (g);
}

void ImageButton::mouseDownForControl (const juce::MouseEvent&)
{
    pressed = true;
    repaint();
}

void ImageButton::mouseDrag (const juce::MouseEvent& e)
{
    const bool inside = getLocalBounds().contains (e.getPosition());

    if (pressed != inside && ! e.mods.isPopupMenu())
    {
        pressed = inside;
        repaint();
    }
}

void ImageButton::mouseUp (const juce::MouseEvent& e)
{
    if (! pressed)
        return;

    pressed = false;
    repaint();

    if (getLocalBounds().contains (e.getPosition()))
        activate();
}

void ImageButton::activate()
{
    const int count = param.getNormalisableRange().end > 0.0f ? juce::roundToInt (param.getNormalisableRange().end) + 1 : 2;
    const int index = juce::roundToInt (param.convertFrom0to1 (param.getValue()));

    switch (mode)
    {
        case Mode::toggle:     attachment->setValueAsCompleteGesture (param.getValue() >= 0.5f ? 0.0f : 1.0f); break;
        case Mode::option:     attachment->setValueAsCompleteGesture ((float) option); break; // radio: never turns off
        case Mode::cycleLed:
        case Mode::cycleCount: attachment->setValueAsCompleteGesture ((float) ((index + 1) % count)); break;
    }
}

bool ImageButton::keyPressed (const juce::KeyPress& key)
{
    if (isActivationKey (key))
        return activate(), true;

    return false;
}

juce::Path ImageButton::getLearnRing() const
{
    // The 25 x 36 cap (its top 2 px below the frame top), 6 px outside (08-ui.md § Learn state).
    juce::Path p;
    p.addRoundedRectangle (juce::Rectangle<float> (0.0f, 2.0f, 25.0f, 36.0f).expanded (6.0f), 5.0f);
    return p;
}

std::unique_ptr<juce::AccessibilityHandler> ImageButton::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (
        *this, mode == Mode::toggle ? juce::AccessibilityRole::toggleButton : juce::AccessibilityRole::button,
        juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this] { activate(); }),
        juce::AccessibilityHandler::Interfaces { std::make_unique<ReadOnlyText> ([this] { return getStateText(); }) });
}

//==================================================================================================
PanelButton::PanelButton (const juce::String& title, const Filmstrip& s)
    : strip (s)
{
    setTitle (title);
    setWantsKeyboardFocus (true);
    setMouseClickGrabsKeyboardFocus (false);
}

void PanelButton::paint (juce::Graphics& g)
{
    const bool lit = isLit != nullptr && isLit();
    strip.draw (g, PanelImages::buttonFrame (lit ? PanelImages::ledOn : PanelImages::ledOff, pressed), getLocalBounds().toFloat());

    if (hasKeyboardFocus (false))
    {
        g.setColour (colours::accent.withAlpha (0.8f));
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 3.0f, 1.0f);
    }
}

void PanelButton::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
    {
        pressed = true;
        repaint();
    }
}

void PanelButton::mouseDrag (const juce::MouseEvent& e)
{
    const bool inside = getLocalBounds().contains (e.getPosition());

    if (pressed != inside && e.mouseWasDraggedSinceMouseDown())
    {
        pressed = inside;
        repaint();
    }
}

void PanelButton::mouseUp (const juce::MouseEvent& e)
{
    if (! pressed)
        return;

    pressed = false;
    repaint();

    if (getLocalBounds().contains (e.getPosition()) && onClick != nullptr)
        onClick();
}

bool PanelButton::keyPressed (const juce::KeyPress& key)
{
    if (isActivationKey (key) && onClick != nullptr)
        return onClick(), true;

    return false;
}

std::unique_ptr<juce::AccessibilityHandler> PanelButton::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (
        *this, juce::AccessibilityRole::button,
        juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press, [this]
                                                {
                                                    if (onClick != nullptr)
                                                        onClick();
                                                }));
}
} // namespace p5x::ui
