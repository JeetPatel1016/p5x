// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "debug/DebugConsole.h"
#include "standalone/SettingsDialog.h"
#include "ui/PanelAssets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <map>
#include <set>

namespace
{
// Every panel control carries "p5x.param" (and "p5x.option" for a Choice drawn as one button per option).
void collectControls (juce::Component& component, std::multimap<juce::String, int>& found)
{
    const auto& props = component.getProperties();

    if (props.contains ("p5x.param"))
        found.emplace (props["p5x.param"].toString(), props.contains ("p5x.option") ? (int) props["p5x.option"] : -1);

    for (auto* child : component.getChildren())
        collectControls (*child, found);
}
} // namespace

TEST_CASE ("Panel: exactly one control per parameter, one button per option for LFO shape", "[plugin][ui]")
{
    // 08-ui.md § Tests: every parameter except bend_range has exactly one panel control; a Choice
    // drawn as buttons has exactly one button per option (Filter Keyboard and Voices are one
    // cycling button each).
    P5XAudioProcessor processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditorAndMakeActive());
    REQUIRE (editor != nullptr);

    std::multimap<juce::String, int> found;
    collectControls (*editor, found);

    for (const auto* id : p5x::params::kAllIds)
    {
        INFO (id);
        const juce::String paramId (id);

        if (paramId == p5x::params::id::bendRange)
        {
            REQUIRE (found.count (paramId) == 0);
        }
        else if (paramId == p5x::params::id::lfoShape)
        {
            auto* choice = dynamic_cast<juce::AudioParameterChoice*> (processor.getParameterByIndex (processor.getParameterIndex (paramId)));
            REQUIRE (choice != nullptr);
            REQUIRE ((int) found.count (paramId) == choice->choices.size());

            std::set<int> options;
            const auto range = found.equal_range (paramId);

            for (auto it = range.first; it != range.second; ++it)
                options.insert (it->second);

            REQUIRE ((int) options.size() == choice->choices.size());
            REQUIRE (*options.begin() == 0);
        }
        else
        {
            REQUIRE (found.count (paramId) == 1);
        }
    }

    REQUIRE ((int) found.size() == p5x::params::kNumParameters - 1 + 2); // no bend_range; LFO shape has 3

    editor.reset();
}

TEST_CASE ("Panel art: frame counts and sizes match the asset table", "[plugin][ui]")
{
    // 13-art-pipeline.md § Asset list and § Tests.
    juce::SharedResourcePointer<p5x::ui::PanelImages> images;
    const auto& layout = p5x::ui::PanelLayout::get();
    REQUIRE (layout.width == 2034);
    REQUIRE (layout.height == 1021);
    REQUIRE (layout.whiteKeys.size() == 36);
    REQUIRE (layout.blackKeys.size() == 25);

    struct Expected
    {
        const p5x::ui::Filmstrip* strip;
        int w, h, frames;
    };

    const Expected expected[] = {
        { &images->panel, 2034, 1021, 1 },     { &images->knob, 60, 60, 128 },
        { &images->knobAlt, 60, 60, 128 },     { &images->button, 25, 39, 6 },
        { &images->wheelPitch, 36, 189, 65 },  { &images->wheelMod, 36, 189, 65 },
        { &images->keyWhite, 42, 325, 2 },     { &images->keyBlack, 23, 180, 2 },
    };

    for (const auto& e : expected)
    {
        REQUIRE (e.strip->isValid());
        REQUIRE (e.strip->image1x.getWidth() == e.w);
        REQUIRE (e.strip->image1x.getHeight() == e.h * e.frames);
        REQUIRE (e.strip->frames == e.frames);

        if (e.strip->image2x.isValid()) // the @2x set, when present, is exactly twice the size
        {
            REQUIRE (e.strip->image2x.getWidth() == e.w * 2);
            REQUIRE (e.strip->image2x.getHeight() == e.h * e.frames * 2);
        }
    }
}

TEST_CASE ("Knob frame for a value: 0, 50 and 100 % land on the first, middle and last frame", "[plugin][ui]")
{
    using p5x::ui::Filmstrip;
    REQUIRE (Filmstrip::frameForValue (0.0f, 128) == 0);
    REQUIRE (Filmstrip::frameForValue (1.0f, 128) == 127);
    REQUIRE (Filmstrip::frameForValue (0.5f, 128) == 64);  // −135° + 270° × 64/127 ≈ 1° past straight up
    REQUIRE (Filmstrip::frameForValue (0.5f, 65) == 32);   // wheels: exactly the centre frame
    REQUIRE (Filmstrip::frameForValue (-3.0f, 128) == 0);
    REQUIRE (Filmstrip::frameForValue (7.0f, 128) == 127);
    REQUIRE (Filmstrip::frameForValue (std::numeric_limits<float>::quiet_NaN(), 128) == 0);
}

TEST_CASE ("Editor opens at the saved scale (50 / 70 / 100 %) with every control inside the panel", "[plugin][ui]")
{
    for (const float scale : { 0.5f, 0.7f, 1.0f })
    {
        INFO (scale);
        P5XAudioProcessor processor;
        processor.setWindowScale (scale);
        std::unique_ptr<juce::AudioProcessorEditor> editor (processor.createEditorAndMakeActive());
        REQUIRE (editor != nullptr);
        REQUIRE (editor->getWidth() == juce::roundToInt (2034.0f * scale));
        REQUIRE (editor->getHeight() == juce::roundToInt (1021.0f * scale));

        auto& panel = static_cast<P5XAudioProcessorEditor&> (*editor).getPanel();
        const auto panelBounds = panel.getLocalBounds();

        for (auto* child : panel.getChildren())
        {
            INFO (child->getTitle());
            REQUIRE (panelBounds.contains (child->getBounds()));
        }

        // The scaled panel exactly fills the editor.
        const auto shown = panel.getBoundsInParent();
        REQUIRE (std::abs (shown.getWidth() - editor->getWidth()) <= 1);
        REQUIRE (std::abs (shown.getHeight() - editor->getHeight()) <= 1);

        editor.reset();
    }
}

TEST_CASE ("Window scale: 70 % for a new instance, clamped to 50-100 %, saved with the state", "[plugin][ui][state]")
{
    P5XAudioProcessor fresh;
    REQUIRE (fresh.getWindowScale() == Catch::Approx (0.7f));

    fresh.setWindowScale (3.0f);
    REQUIRE (fresh.getWindowScale() == Catch::Approx (1.0f));
    fresh.setWindowScale (0.1f);
    REQUIRE (fresh.getWindowScale() == Catch::Approx (0.5f));

    fresh.setWindowScale (0.62f);
    juce::MemoryBlock state;
    fresh.getStateInformation (state);

    P5XAudioProcessor restored;
    restored.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (restored.getWindowScale() == Catch::Approx (0.62f).margin (1e-4));
}

TEST_CASE ("Debug console and settings dialog build without a window", "[plugin][ui]")
{
    P5XAudioProcessor processor;

    {
        p5x::debug::DebugConsole console (processor);
        REQUIRE (console.getWidth() > 0);
    }

    {
        p5x::standalone::SettingsDialog settings (processor);
        REQUIRE (settings.getHeight() > 0); // plugin build: MIDI and HQ items only
    }
}

TEST_CASE ("Panel keyboard state: keys stay down while the pedal holds them; wheels follow MIDI", "[plugin][ui]")
{
    P5XAudioProcessor p (false);
    p.prepareToPlay (48000.0, 256);
    juce::AudioBuffer<float> buffer (2, 256);

    auto send = [&] (std::initializer_list<juce::MidiMessage> messages)
    {
        juce::MidiBuffer midi;
        for (const auto& m : messages)
            midi.addEvent (m, 0);
        p.processBlock (buffer, midi);
    };

    send ({ juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), juce::MidiMessage::noteOn (1, 64, (juce::uint8) 100) });
    REQUIRE (p.isNoteShownDown (60));
    REQUIRE_FALSE (p.isNoteShownDown (62)); // only the pressed notes

    send ({ juce::MidiMessage::controllerEvent (1, 64, 127), juce::MidiMessage::noteOff (1, 60) });
    REQUIRE_FALSE (p.isNoteHeld (60));
    REQUIRE (p.isNoteShownDown (60)); // the pedal holds it

    send ({ juce::MidiMessage::controllerEvent (1, 64, 0) });
    REQUIRE_FALSE (p.isNoteShownDown (60));
    REQUIRE (p.isNoteShownDown (64)); // still held by its key

    send ({ juce::MidiMessage::pitchWheel (1, 16383), juce::MidiMessage::controllerEvent (1, 1, 127) });
    REQUIRE (p.getPitchWheelPosition() == Catch::Approx (1.0f));
    REQUIRE (p.getModWheelPosition() == Catch::Approx (1.0f));
}
