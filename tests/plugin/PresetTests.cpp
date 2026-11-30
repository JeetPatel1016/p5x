// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "plugin/TestProcessor.h"

#include "AppPaths.h"
#include "presets/PresetManager.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <set>

using namespace p5x::test;
using p5x::presets::PresetData;
using p5x::presets::PresetManager;
namespace file = p5x::presets::file;

namespace
{
// ctest runs test cases in parallel processes: each preset test gets its own data folder, so user
// presets written by one never show up in another.
struct ScopedDataDir
{
    explicit ScopedDataDir (const juce::String& name)
        : previous (juce::SystemStats::getEnvironmentVariable ("P5X_DATA_DIR", {}))
    {
        const auto base = previous.isNotEmpty() ? juce::File (previous) : juce::File::getSpecialLocation (juce::File::tempDirectory);
        dir = base.getChildFile ("presets-" + name);
        dir.deleteRecursively();
        dir.createDirectory();
        _putenv_s ("P5X_DATA_DIR", dir.getFullPathName().toRawUTF8());
    }

    ~ScopedDataDir()
    {
        _putenv_s ("P5X_DATA_DIR", previous.toRawUTF8());
        dir.deleteRecursively();
    }

    juce::String previous;
    juce::File dir;
};

void clearUserPresets()
{
    PresetManager::userPresetDir().deleteRecursively();
}

std::vector<float> normalisedValues (P5XAudioProcessor& p)
{
    std::vector<float> v;

    for (int i = 0; i < p5x::params::kNumParameters; ++i)
        v.push_back (p.getParameterByIndex (i)->getValue());

    return v;
}

void randomise (P5XAudioProcessor& p, juce::Random& random)
{
    for (int i = 0; i < p5x::params::kNumParameters; ++i)
    {
        auto* param = p.getParameterByIndex (i);
        param->setValueNotifyingHost (param->convertTo0to1 (param->convertFrom0to1 (random.nextFloat()))); // snapped
    }
}

juce::RangedAudioParameter& byId (P5XAudioProcessor& p, const char* id)
{
    return *p.getParameterByIndex (p.getParameterIndex (id));
}
} // namespace

TEST_CASE ("Factory presets: Init + 39 patches, unique names, known categories", "[plugin][presets]")
{
    ScopedDataDir dataDir ("t1");
    clearUserPresets();
    P5XAudioProcessor p (false);
    auto& presets = p.getPresetManager();

    REQUIRE (presets.getNumFactoryPresets() == 40);
    REQUIRE (presets.getNumPresets() == 40);
    REQUIRE (presets.getEntry (0).name == "Init");

    const std::set<juce::String> categories { "Bass", "Brass", "Keys", "Lead", "Pad", "Poly", "FX", "Sync", "Poly-Mod" };
    std::set<juce::String> names;

    for (int i = 0; i < 40; ++i)
    {
        const auto& e = presets.getEntry (i);
        INFO (e.name);
        REQUIRE (e.factory);
        REQUIRE (names.insert (e.name).second);
        REQUIRE (e.data.values.size() == (size_t) p5x::params::kNumParameters - 1); // all but bend_range

        if (i > 0)
            REQUIRE (categories.count (e.category) == 1);

        // Every value in the file is readable: nothing falls back to the default by accident.
        for (const auto& [id, text] : e.data.values)
        {
            INFO (id << " = " << text);
            auto& param = byId (p, id.toRawUTF8());

            if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&param))
                REQUIRE (choice->choices.contains (text));
            else
                REQUIRE (text.containsOnly ("0123456789+-.eE"));
        }
    }

    // Init is all defaults.
    REQUIRE (presets.load (0));

    for (int i = 0; i < p5x::params::kNumParameters; ++i)
        REQUIRE (p.getParameterByIndex (i)->getValue() == Catch::Approx (p.getParameterByIndex (i)->getDefaultValue()).margin (1e-6));
}

TEST_CASE ("Factory presets: each one sounds and stays below full scale", "[plugin][presets]")
{
    ScopedDataDir dataDir ("t2");
    clearUserPresets();
    P5XAudioProcessor p (false);
    p.prepareToPlay (48000.0, 512);
    auto& presets = p.getPresetManager();

    for (int i = 0; i < presets.getNumFactoryPresets(); ++i)
    {
        INFO (presets.getEntry (i).name);
        REQUIRE (presets.load (i));
        p.processBlock (*std::make_unique<juce::AudioBuffer<float>> (2, 512), *std::make_unique<juce::MidiBuffer>());

        float loudest = 0.0f;

        for (int block = 0; block < 94 * 2; ++block) // 2 s: a chord held 1.5 s, then released
        {
            juce::MidiBuffer midi;

            if (block == 0)
                for (const int note : { 48, 52, 55 })
                    midi.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);

            if (block == 140)
                for (const int note : { 48, 52, 55 })
                    midi.addEvent (juce::MidiMessage::noteOff (1, note), 0);

            juce::AudioBuffer<float> buffer (2, 512);
            p.processBlock (buffer, midi);
            loudest = std::max (loudest, buffer.getMagnitude (0, 512));
        }

        REQUIRE (loudest > 0.01f);  // audible
        REQUIRE (loudest < 0.999f); // never pinned at full scale

        // Silence between presets so one patch's tail doesn't spill into the next measurement.
        p.panic();
        juce::AudioBuffer<float> buffer (2, 512);
        juce::MidiBuffer none;

        for (int block = 0; block < 4; ++block)
            p.processBlock (buffer, none);
    }
}

TEST_CASE ("Preset round trip in real units: save then load, each param within 1e-4", "[plugin][presets]")
{
    ScopedDataDir dataDir ("t3");
    clearUserPresets();
    juce::Random random (20261130);
    P5XAudioProcessor p (false);
    auto& presets = p.getPresetManager();

    for (int round = 0; round < 5; ++round)
    {
        randomise (p, random);
        const auto saved = normalisedValues (p);
        const int bendBefore = juce::roundToInt (byId (p, "bend_range").convertFrom0to1 (byId (p, "bend_range").getValue()));

        REQUIRE (presets.saveUserPreset ("Round " + juce::String (round), false) == PresetManager::SaveResult::saved);
        REQUIRE (presets.getCurrentName() == "Round " + juce::String (round));
        REQUIRE (presets.getCurrentIndex() >= 40);

        randomise (p, random);
        byId (p, "bend_range").setValueNotifyingHost (byId (p, "bend_range").convertTo0to1 (7.0f));
        REQUIRE (presets.load (presets.getCurrentIndex()));

        for (int i = 0; i < p5x::params::kNumParameters; ++i)
        {
            auto* param = p.getParameterByIndex (i);
            INFO (param->getParameterID());

            if (param->getParameterID() == "bend_range")
                REQUIRE (juce::roundToInt (param->convertFrom0to1 (param->getValue())) == 7); // a preset never changes it
            else
                REQUIRE (param->getValue() == Catch::Approx (saved[(size_t) i]).margin (1e-4));
        }

        juce::ignoreUnused (bendBefore);
    }

    clearUserPresets();
}

TEST_CASE ("Preset files: unknown IDs ignored, missing ones default, values clamped, bad labels default", "[plugin][presets]")
{
    ScopedDataDir dataDir ("t4");
    P5XAudioProcessor p (false);
    const auto xml = juce::parseXML (R"(<P5XPreset version="1" name="Odd" category="FX">
        <Param id="no_such_param" value="12"/>
        <Param id="flt_cutoff" value="99999"/>
        <Param id="flt_res" value="banana"/>
        <Param id="flt_kbd" value="Half"/>
        <Param id="lfo_shape" value="Sine"/>
        <Param id="osc_a_pulse" value="1"/>
        <Param id="bend_range" value="12"/>
    </P5XPreset>)");
    REQUIRE (xml != nullptr);

    PresetData data;
    REQUIRE (file::fromXml (*xml, data));
    REQUIRE (data.name == "Odd");

    auto real = [&] (const char* id) { auto& prm = byId (p, id); return prm.convertFrom0to1 (file::normalisedValueFor (data, prm)); };
    REQUIRE (real ("flt_cutoff") == Catch::Approx (20000.0f));          // clamped
    REQUIRE (real ("flt_res") == Catch::Approx (0.0f));                 // unreadable → default
    REQUIRE (real ("flt_kbd") == Catch::Approx (1.0f));                 // "Half" by label
    REQUIRE (real ("lfo_shape") == Catch::Approx (1.0f));               // unknown label → default (Triangle)
    REQUIRE (real ("osc_a_pulse") == Catch::Approx (1.0f));
    REQUIRE (real ("mix_osc_b") == Catch::Approx (0.8f));               // missing → default
    REQUIRE (real ("bend_range") == Catch::Approx (2.0f));              // never read from a preset

    REQUIRE_FALSE (file::fromXml (juce::XmlElement ("SomethingElse"), data));

    // Writing: Bool 0/1, Choice by label, no bend_range.
    const auto written = file::toXml (file::capture ({ &byId (p, "osc_a_saw"), &byId (p, "flt_kbd"), &byId (p, "bend_range") }, "W", "Pad"));
    REQUIRE (written->getChildByAttribute ("id", "osc_a_saw")->getStringAttribute ("value") == "1");
    REQUIRE (written->getChildByAttribute ("id", "flt_kbd")->getStringAttribute ("value") == "Off");
    REQUIRE (written->getChildByAttribute ("id", "bend_range") == nullptr);
}

TEST_CASE ("Presets: edited flag, prev/next wrap, save never overwrites without asking", "[plugin][presets]")
{
    ScopedDataDir dataDir ("t5");
    clearUserPresets();
    P5XAudioProcessor p (false);
    auto& presets = p.getPresetManager();

    REQUIRE (presets.load (3));
    REQUIRE_FALSE (presets.isEdited());
    setParam (p, "flt_cutoff", 777.0f);
    REQUIRE (presets.isEdited());
    REQUIRE (presets.load (3));
    REQUIRE_FALSE (presets.isEdited());

    // The bend range isn't part of a preset, so changing it isn't an edit.
    setParam (p, "bend_range", 5.0f);
    REQUIRE_FALSE (presets.isEdited());

    REQUIRE (presets.load (0));
    presets.previous();
    REQUIRE (presets.getCurrentIndex() == 39); // wraps backwards to the last preset
    presets.next();
    REQUIRE (presets.getCurrentIndex() == 0);

    REQUIRE (presets.saveUserPreset ("Mine", false) == PresetManager::SaveResult::saved);
    REQUIRE (presets.saveUserPreset ("Mine", false) == PresetManager::SaveResult::exists);
    REQUIRE (presets.saveUserPreset ("Mine", true) == PresetManager::SaveResult::saved);
    REQUIRE (presets.saveUserPreset ("   ", false) == PresetManager::SaveResult::invalidName);
    REQUIRE (presets.getNumPresets() == 41);
    REQUIRE (presets.getEntry (40).name == "Mine");

    presets.load (39);
    presets.next();
    REQUIRE (presets.getCurrentIndex() == 40); // user presets follow the factory ones
    presets.next();
    REQUIRE (presets.getCurrentIndex() == 0);

    clearUserPresets();
}

TEST_CASE ("Preset load doesn't change the MIDI map or settings", "[plugin][presets]")
{
    ScopedDataDir dataDir ("t6");
    clearUserPresets();
    P5XAudioProcessor p (false);
    p.getMidiLearn().setMapping (74, p.getParameterIndex ("flt_cutoff"));
    p.getMidiLearn().setMapping (71, p.getParameterIndex ("flt_res"));
    p.setMidiChannel (3);
    p.setProgramChangeEnabled (true);
    p.setHqMode (true);

    REQUIRE (p.getPresetManager().load (12));

    REQUIRE (p.getMidiLearn().getNumMappings() == 2);
    REQUIRE (p.getMidiLearn().getCcForParam (p.getParameterIndex ("flt_cutoff")) == 74);
    REQUIRE (p.getMidiChannel() == 3);
    REQUIRE (p.isProgramChangeEnabled());
    REQUIRE (p.isHqMode());
}

TEST_CASE ("Program Change loads preset N on the message thread, only when enabled", "[plugin][presets][midi]")
{
    ScopedDataDir dataDir ("t7");
    clearUserPresets();
    P5XAudioProcessor p (false);
    p.prepareToPlay (48000.0, 256);

    auto sendProgram = [&] (int n)
    {
        juce::AudioBuffer<float> buffer (2, 256);
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::programChange (1, n), 0);
        p.processBlock (buffer, midi);
        p.serviceMessageThread();
    };

    sendProgram (7);
    REQUIRE (p.getPresetManager().getCurrentIndex() == 0); // disabled by default

    p.setProgramChangeEnabled (true);
    sendProgram (7);
    REQUIRE (p.getPresetManager().getCurrentIndex() == 7);
    REQUIRE (p.getPresetManager().getCurrentName() == p.getPresetManager().getEntry (7).name);

    sendProgram (120); // no such preset: nothing changes
    REQUIRE (p.getPresetManager().getCurrentIndex() == 7);
}

TEST_CASE ("Plugin state keeps the preset name, index and edited flag", "[plugin][presets][state]")
{
    ScopedDataDir dataDir ("t8");
    clearUserPresets();
    P5XAudioProcessor a (false);
    REQUIRE (a.getPresetManager().load (21));
    setParam (a, "flt_res", 0.33f);

    juce::MemoryBlock state;
    a.getStateInformation (state);

    P5XAudioProcessor b (false);
    b.setStateInformation (state.getData(), (int) state.getSize());
    REQUIRE (b.getPresetManager().getCurrentIndex() == 21);
    REQUIRE (b.getPresetManager().getCurrentName() == a.getPresetManager().getEntry (21).name);
    REQUIRE (b.getPresetManager().isEdited());
    REQUIRE (getParam (b, "flt_res") == Catch::Approx (0.33f).margin (1e-4));
}

TEST_CASE ("Dump state: every parameter, map, settings, seed, voices and build info", "[plugin][debug]")
{
    ScopedDataDir dataDir ("t9");
    P5XAudioProcessor p (false);
    p.getMidiLearn().setMapping (74, p.getParameterIndex ("flt_cutoff"));
    const auto text = p.createStateDump();

    for (const auto* id : p5x::params::kAllIds)
    {
        INFO (id);
        REQUIRE (text.contains ("\n" + juce::String (id) + "="));
    }

    for (const auto* section : { "[Preset]", "[Parameters]", "[MidiMap]", "[Settings]", "[Voices]", "Build: version" })
        REQUIRE (text.contains (section));

    REQUIRE (text.contains ("cc74=flt_cutoff"));
    REQUIRE (text.contains ("seed="));

    const auto dumped = p.dumpState();
    REQUIRE (dumped.existsAsFile());
    REQUIRE (dumped.getParentDirectory() == p5x::paths::appDataDir().getChildFile ("dumps"));
    dumped.deleteFile();
}
