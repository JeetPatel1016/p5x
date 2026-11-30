// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "ui/MainPanel.h"
#include "PluginProcessor.h"
#include "ui/LookAndFeelP5X.h"

#include <cmath>

namespace p5x::ui
{
namespace
{
const juce::Colour kSegmentLit { 0xffff8a1f }; // 08-ui.md § Preset display
const juce::Colour kPresetName { 0xffb8b4ac }; // small light-grey line under the display

// The seven segments of one digit in a 0…1 box: a (top), b, c, d (bottom), e, f, g (middle).
juce::Path segment (int index, juce::Rectangle<float> cell)
{
    const float w = cell.getWidth(), h = cell.getHeight(), t = w * 0.17f, gap = t * 0.18f;
    const float x0 = cell.getX(), y0 = cell.getY(), mid = y0 + h * 0.5f;

    auto horizontal = [&] (float y)
    {
        juce::Path p;
        const float l = x0 + gap + t * 0.5f, r = x0 + w - gap - t * 0.5f;
        p.addQuadrilateral (l, y, l + t * 0.5f, y - t * 0.5f, r - t * 0.5f, y - t * 0.5f, r, y);
        p.addQuadrilateral (l, y, r, y, r - t * 0.5f, y + t * 0.5f, l + t * 0.5f, y + t * 0.5f);
        return p;
    };

    auto vertical = [&] (float x, float top, float bottom)
    {
        juce::Path p;
        const float tt = top + gap + t * 0.5f, bb = bottom - gap - t * 0.5f;
        p.addQuadrilateral (x, tt, x + t * 0.5f, tt + t * 0.5f, x + t * 0.5f, bb - t * 0.5f, x, bb);
        p.addQuadrilateral (x, tt, x, bb, x - t * 0.5f, bb - t * 0.5f, x - t * 0.5f, tt + t * 0.5f);
        return p;
    };

    const float left = x0 + t * 0.5f, right = x0 + w - t * 0.5f, top = y0 + t * 0.5f, bottom = y0 + h - t * 0.5f;

    switch (index)
    {
        case 0: return horizontal (top);
        case 1: return vertical (right, top, mid);
        case 2: return vertical (right, mid, bottom);
        case 3: return horizontal (bottom);
        case 4: return vertical (left, mid, bottom);
        case 5: return vertical (left, top, mid);
        default: return horizontal (mid);
    }
}

constexpr uint8_t kDigitSegments[10] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f };
} // namespace

//==================================================================================================
// Settings gear, drawn in code (layout area "settings").
class MainPanel::Gear final : public juce::Component, public juce::SettableTooltipClient
{
public:
    Gear()
    {
        setTitle ("Settings");
        setTooltip ("Settings");
        setWantsKeyboardFocus (true);
        setMouseClickGrabsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    std::function<void()> onClick;

    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced (1.5f);
        const auto c = b.getCentre();
        const float outer = b.getWidth() * 0.5f, inner = outer * 0.72f;
        juce::Path gearPath;

        for (int i = 0; i < 16; ++i) // 8 teeth
        {
            const float a0 = juce::MathConstants<float>::twoPi * (float) i / 16.0f;
            const float r = (i % 2 == 0) ? outer : inner;
            const float a1 = a0 + juce::MathConstants<float>::twoPi / 16.0f;
            const auto p0 = c.getPointOnCircumference (r, a0), p1 = c.getPointOnCircumference (r, a1);

            if (i == 0)
                gearPath.startNewSubPath (p0);
            else
                gearPath.lineTo (p0);

            gearPath.lineTo (p1);
        }

        gearPath.closeSubPath();
        gearPath.addEllipse (juce::Rectangle<float> (outer * 0.7f, outer * 0.7f).withCentre (c));
        gearPath.setUsingNonZeroWinding (false);

        g.setColour ((isMouseOver() ? colours::text : colours::label).withAlpha (0.9f));
        g.fillPath (gearPath);

        if (hasKeyboardFocus (false))
        {
            g.setColour (colours::accent);
            g.drawRect (getLocalBounds().toFloat(), 1.0f);
        }
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (getLocalBounds().contains (e.getPosition()) && onClick != nullptr)
            onClick();
    }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if ((key == juce::KeyPress::returnKey || key == juce::KeyPress::spaceKey) && onClick != nullptr)
            return onClick(), true;

        return false;
    }
};

//==================================================================================================
MainPanel::MainPanel (P5XAudioProcessor& p)
    : processor (p), layout (PanelLayout::get())
{
    setSize (layout.width, layout.height);
    setOpaque (true);

    const auto& img = *images;

    for (const auto& c : layout.controls)
    {
        std::unique_ptr<ParamControl> control;

        if (c.type == "knob" || c.type == "knob_alt")
        {
            control = std::make_unique<ImageKnob> (processor, c.id, c.type == "knob_alt" ? img.knobAlt : img.knob);
        }
        else if (c.type == "cycle")
        {
            const auto mode = c.id == params::id::perfVoices ? ImageButton::Mode::cycleCount : ImageButton::Mode::cycleLed;
            control = std::make_unique<ImageButton> (processor, c.id, mode, 0, img.button);
            if (mode == ImageButton::Mode::cycleCount)
                voicesButton = static_cast<ImageButton*> (control.get());
        }
        else if (c.id.containsChar ('#')) // one button per option of a Choice: "lfo_shape#triangle"
        {
            const auto paramId = c.id.upToFirstOccurrenceOf ("#", false, false);
            const auto optionName = c.id.fromFirstOccurrenceOf ("#", false, false);
            auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.getParameterByIndex (processor.getParameterIndex (paramId)));
            jassert (choice != nullptr);
            int option = 0;

            if (choice != nullptr)
                for (int k = 0; k < choice->choices.size(); ++k)
                    if (choice->choices[k].equalsIgnoreCase (optionName))
                        option = k;

            control = std::make_unique<ImageButton> (processor, paramId, ImageButton::Mode::option, option, img.button);
        }
        else
        {
            control = std::make_unique<ImageButton> (processor, c.id, ImageButton::Mode::toggle, 0, img.button);
        }

        control->setBounds (c.bounds.getSmallestIntegerContainer());
        addAndMakeVisible (*control);
        controls.push_back (std::move (control));
    }

    // Preset buttons: on the panel now; presets themselves arrive with milestone 6.
    auto makeButton = [this, &img] (std::unique_ptr<PanelButton>& b, const juce::String& title, const char* areaId)
    {
        b = std::make_unique<PanelButton> (title, img.button);
        b->setTooltip (title);
        b->setBounds (area (areaId).getSmallestIntegerContainer());
        addAndMakeVisible (*b);
    };

    makeButton (presetPrev, "Previous preset", "preset_prev");
    makeButton (presetNext, "Next preset", "preset_next");
    makeButton (presetSave, "Save preset", "preset_save");
    presetPrev->onClick = [this] { processor.getPresetManager().previous(); };
    presetNext->onClick = [this] { processor.getPresetManager().next(); };
    presetSave->onClick = [this] { savePreset(); };
    makeButton (debugButton, "Debug console", "debug");
    debugButton->onClick = [this] { if (onToggleDebug) onToggleDebug(); };
    debugButton->isLit = [this] { return isDebugOpen != nullptr && isDebugOpen(); };

    gear = std::make_unique<Gear>();
    gear->setBounds (area ("settings").getSmallestIntegerContainer());
    gear->onClick = [this] { if (onSettings) onSettings(); };
    addAndMakeVisible (*gear);

    pitchWheel = std::make_unique<PanelWheel> (processor, img.wheelPitch, true);
    modWheel = std::make_unique<PanelWheel> (processor, img.wheelMod, false);
    pitchWheel->setBounds (area ("wheel_pitch").getSmallestIntegerContainer());
    modWheel->setBounds (area ("wheel_mod").getSmallestIntegerContainer());
    addAndMakeVisible (*pitchWheel);
    addAndMakeVisible (*modWheel);

    keyboard = std::make_unique<PanelKeyboard> (processor, img, area ("keyboard"));
    addAndMakeVisible (*keyboard);

    // The learn status covers the printed subtitle with the panel colour found just right of it.
    if (img.panel.image1x.isValid())
    {
        const auto s = layout.subtitle;
        subtitleBackground = img.panel.image1x.getPixelAt (juce::roundToInt (s.getRight() + 12.0f),
                                                           juce::roundToInt (s.getCentreY()));
    }
}

MainPanel::~MainPanel() = default;

void MainPanel::savePreset()
{
    // Save prompts for a name and writes a user preset (09 § Preset list). Factory presets are never
    // overwritten: saving from one makes a new user preset.
    auto& presets = processor.getPresetManager();
    dialog = std::make_unique<juce::AlertWindow> ("Save preset", "Name for the new user preset:", juce::MessageBoxIconType::NoIcon);
    dialog->addTextEditor ("name", presets.getCurrentName(), {});
    dialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    dialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    dialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe = SafePointer<MainPanel> (this)] (int result)
    {
        if (safe == nullptr || safe->dialog == nullptr)
            return;

        const auto name = safe->dialog->getTextEditorContents ("name");
        safe->dialog.reset();

        if (result != 1)
            return;

        switch (safe->processor.getPresetManager().saveUserPreset (name, false))
        {
            case presets::PresetManager::SaveResult::exists:
                safe->askToReplace (name);
                break;
            case presets::PresetManager::SaveResult::invalidName:
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Save preset").withMessage ("That name can't be used for a file.").withButton ("OK"), nullptr);
                break;
            case presets::PresetManager::SaveResult::failed:
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("Save preset").withMessage ("Couldn't write the preset file.").withButton ("OK"), nullptr);
                break;
            case presets::PresetManager::SaveResult::saved:
                P5X_LOG (Info, State, safe->processor.getInstanceId(), "Preset saved: %s", safe->processor.getPresetManager().getCurrentName().toRawUTF8());
                break;
        }
    }), false);
}

void MainPanel::askToReplace (const juce::String& name)
{
    // Overwriting an existing user preset asks for confirmation (09 § Preset list).
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle ("Replace preset?")
                                      .withMessage ("A user preset named \"" + presets::PresetManager::sanitiseName (name) + "\" already exists. Replace it?")
                                      .withButton ("Replace")
                                      .withButton ("Cancel"),
                                  [safe = SafePointer<MainPanel> (this), name] (int result)
                                  {
                                      if (safe != nullptr && result == 1
                                          && safe->processor.getPresetManager().saveUserPreset (name, true) == presets::PresetManager::SaveResult::saved)
                                          P5X_LOG (Info, State, safe->processor.getInstanceId(), "Preset replaced: %s", name.toRawUTF8());
                                  });
}

juce::Rectangle<float> MainPanel::area (const char* id) const
{
    const auto it = layout.areas.find (id);
    jassert (it != layout.areas.end());
    return it != layout.areas.end() ? it->second : juce::Rectangle<float>();
}

void MainPanel::paint (juce::Graphics& g)
{
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    images->panel.draw (g, 0, getLocalBounds().toFloat());
    drawPresetDisplay (g);

    // MIDI light: 80 ms flash (08-ui.md § Components).
    const auto led = area ("midi_led");
    g.setColour (midiLit ? colours::accent : colours::ledOff);
    g.fillEllipse (led);

    if (midiLit)
    {
        g.setColour (colours::accent.withAlpha (0.25f));
        g.fillEllipse (led.expanded (3.0f));
    }

    g.setColour (colours::label);
    g.setFont (LookAndFeelP5X::font (12.0f));
    g.drawText (cpuText, area ("cpu"), juce::Justification::centredLeft, false);

    // Voices count beside its button (Kode Mono, accent).
    if (voicesButton != nullptr)
    {
        const auto b = voicesButton->getBounds().toFloat();
        g.setColour (colours::accent);
        g.setFont (LookAndFeelP5X::font (13.0f, true));
        g.drawText (voicesButton->getParam().getCurrentValueAsText(),
                    juce::Rectangle<float> (b.getRight() + 4.0f, b.getY() + 2.0f, 24.0f, 14.0f),
                    juce::Justification::centredLeft, false);
    }

    if (learnStatus.isNotEmpty())
    {
        const auto s = layout.subtitle.expanded (4.0f, 2.0f);
        g.setColour (subtitleBackground);
        g.fillRect (s.withWidth (juce::jmax (s.getWidth(), 520.0f)));
        g.setColour (colours::accent);
        g.setFont (LookAndFeelP5X::font (14.0f));
        g.drawFittedText (learnStatus, s.withWidth (520.0f).toNearestInt(), juce::Justification::centredLeft, 2);
    }
}

void MainPanel::drawPresetDisplay (juce::Graphics& g) const
{
    // 3-digit 7-segment readout drawn in code (08-ui.md § Preset display); "---" when the current
    // preset's name isn't in the list (e.g. a project saved with a user preset that's gone).
    const auto& presets = processor.getPresetManager();
    const int number = presets.getCurrentIndex();
    const juce::String name = presets.getCurrentName() + (presets.isEdited() ? " *" : "");

    const auto window = area ("preset_display").reduced (14.0f, 10.0f);
    const float cellW = window.getWidth() / 3.0f;

    for (int d = 0; d < 3; ++d)
    {
        const int digit = number < 0 ? -1 : (number / (d == 0 ? 100 : d == 1 ? 10 : 1)) % 10;
        const auto cell = juce::Rectangle<float> (window.getX() + cellW * (float) d, window.getY(), cellW, window.getHeight())
                              .reduced (cellW * 0.12f, 0.0f);

        for (int s = 0; s < 7; ++s)
        {
            const bool lit = digit < 0 ? s == 6 : ((kDigitSegments[digit] >> s) & 1); // "-" for no number
            const auto path = segment (s, cell);

            if (lit)
            {
                g.setColour (kSegmentLit.withAlpha (0.18f)); // soft glow
                g.strokePath (path, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (kSegmentLit);
            }
            else
            {
                g.setColour (kSegmentLit.withAlpha (0.07f)); // unlit, faintly visible
            }

            g.fillPath (path);
        }
    }

    g.setColour (kPresetName);
    g.setFont (LookAndFeelP5X::font (11.0f));
    g.drawText (name, area ("preset_name"), juce::Justification::centred, true);
}

void MainPanel::paintOverChildren (juce::Graphics& g)
{
    // Learn ring: 2 px accent, pulsing 1.0 ↔ 0.35 at 1 Hz, on every control of the waiting param.
    const int waiting = processor.getMidiLearn().getWaitingParam();

    if (waiting < 0)
        return;

    const double t = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const float alpha = 0.35f + 0.65f * (0.5f + 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * t));
    g.setColour (colours::accent.withAlpha (alpha));

    for (const auto& c : controls)
        if (c->getParamIndex() == waiting)
            g.strokePath (c->getLearnRing(), juce::PathStrokeType (2.0f),
                          juce::AffineTransform::translation (c->getPosition().toFloat()));
}

void MainPanel::setLearnStatus (const juce::String& text)
{
    if (text != learnStatus)
    {
        learnStatus = text;
        repaint (layout.subtitle.expanded (6.0f, 4.0f).withWidth (540.0f).getSmallestIntegerContainer());
    }
}

void MainPanel::tick()
{
    const double now = juce::Time::getMillisecondCounterHiRes();

    if (const auto activity = processor.getMidiActivityCount(); activity != lastMidiActivity)
    {
        lastMidiActivity = activity;
        ledOffAtMs = now + 80.0;
    }

    if (const bool lit = now < ledOffAtMs; lit != midiLit)
    {
        midiLit = lit;
        repaint (area ("midi_led").expanded (4.0f).getSmallestIntegerContainer());
    }

    const auto telemetry = processor.getTelemetry();

    if (auto text = "CPU " + juce::String (telemetry.cpuPercent, 1) + "%"; text != cpuText)
    {
        cpuText = text;
        repaint (area ("cpu").expanded (2.0f, 1.0f).withWidth (70.0f).getSmallestIntegerContainer());
    }

    if (voicesButton != nullptr)
        repaint (voicesButton->getBounds().translated (voicesButton->getWidth() + 2, 0).withWidth (30));

    const auto& presets = processor.getPresetManager();

    if (auto shown = juce::String (presets.getCurrentIndex()) + presets.getCurrentName() + (presets.isEdited() ? "*" : "");
        shown != shownPreset)
    {
        shownPreset = shown;
        repaint (area ("preset_display").getUnion (area ("preset_name")).expanded (4.0f).getSmallestIntegerContainer());
    }

    if (const bool open = isDebugOpen != nullptr && isDebugOpen(); open != debugWasOpen)
    {
        debugWasOpen = open;
        debugButton->repaint();
    }

    // Learn ring: repaint the waiting control's surroundings (and the previous one once).
    const int waiting = processor.getMidiLearn().getWaitingParam();

    for (const auto& c : controls)
        if (c->getParamIndex() == waiting || c->getParamIndex() == lastWaiting)
            repaint (c->getBounds().expanded (10));

    lastWaiting = waiting;
    keyboard->tick();
    pitchWheel->tick();
    modWheel->tick();
}
} // namespace p5x::ui
