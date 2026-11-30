// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "presets/PresetManager.h"
#include "AppPaths.h"
#include "params/ParameterIDs.h"

#include "P5XBinaryData.h"

#include <cmath>

namespace p5x::presets
{
namespace
{
constexpr int kFileVersion = 1;
const juce::String kExtension { ".p5xpreset" };

bool isNumber (const juce::String& text)
{
    const auto t = text.trim();
    return t.isNotEmpty() && t.containsOnly ("0123456789+-.eE") && std::isfinite (t.getDoubleValue());
}

juce::String valueText (juce::RangedAudioParameter& p)
{
    if (dynamic_cast<juce::AudioParameterBool*> (&p) != nullptr)
        return p.getValue() >= 0.5f ? "1" : "0";

    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&p))
        return choice->getCurrentChoiceName();

    if (auto* integer = dynamic_cast<juce::AudioParameterInt*> (&p))
        return juce::String (integer->get());

    // Real units with enough digits that a save/load round trip stays well inside 1e-4.
    return juce::String ((double) p.convertFrom0to1 (p.getValue()), 7);
}
} // namespace

//==================================================================================================
std::unique_ptr<juce::XmlElement> file::toXml (const PresetData& preset)
{
    auto xml = std::make_unique<juce::XmlElement> ("P5XPreset");
    xml->setAttribute ("version", kFileVersion);
    xml->setAttribute ("name", preset.name);
    xml->setAttribute ("author", preset.author);
    xml->setAttribute ("category", preset.category);

    for (const auto& [id, value] : preset.values)
    {
        if (id == params::id::bendRange)
            continue;

        auto* e = xml->createNewChildElement ("Param");
        e->setAttribute ("id", id);
        e->setAttribute ("value", value);
    }

    return xml;
}

bool file::fromXml (const juce::XmlElement& xml, PresetData& preset)
{
    if (! xml.hasTagName ("P5XPreset"))
        return false;

    preset = {};
    preset.name = xml.getStringAttribute ("name").substring (0, 64);
    preset.author = xml.getStringAttribute ("author").substring (0, 64);
    preset.category = xml.getStringAttribute ("category").substring (0, 32);

    for (const auto* e : xml.getChildWithTagNameIterator ("Param"))
    {
        const auto id = e->getStringAttribute ("id");

        if (id.isNotEmpty() && id != params::id::bendRange)
            preset.values.emplace_back (id, e->getStringAttribute ("value"));
    }

    return true;
}

PresetData file::capture (const std::vector<juce::RangedAudioParameter*>& params, const juce::String& name, const juce::String& category)
{
    PresetData preset;
    preset.name = name;
    preset.category = category;

    for (auto* p : params)
        if (p->getParameterID() != params::id::bendRange)
            preset.values.emplace_back (p->getParameterID(), valueText (*p));

    return preset;
}

float file::normalisedValueFor (const PresetData& preset, juce::RangedAudioParameter& param)
{
    const auto id = param.getParameterID();

    for (const auto& [entryId, text] : preset.values)
    {
        if (entryId != id)
            continue;

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (&param))
        {
            // Choice: the option label; an unknown label loads the default (09 § Preset file format).
            const int option = choice->choices.indexOf (text.trim(), true);
            return option >= 0 ? choice->convertTo0to1 ((float) option) : param.getDefaultValue();
        }

        if (! isNumber (text))
            return param.getDefaultValue();

        const auto& range = param.getNormalisableRange();
        const float real = juce::jlimit (range.start, range.end, (float) text.getDoubleValue()); // clamped
        return param.convertTo0to1 (real);
    }

    return param.getDefaultValue(); // missing → default
}

//==================================================================================================
PresetManager::PresetManager (std::vector<juce::RangedAudioParameter*> p, std::function<void()> after)
    : params (std::move (p)), afterLoad (std::move (after))
{
    // Factory presets: every embedded .p5xpreset, in file-name order ("000 Init", "001 …").
    std::vector<std::pair<juce::String, PresetData>> factory;

    for (int i = 0; i < P5XBinary::namedResourceListSize; ++i)
    {
        const juce::String original (P5XBinary::originalFilenames[i]);

        if (! original.endsWithIgnoreCase (kExtension))
            continue;

        int size = 0;
        const auto* data = P5XBinary::getNamedResource (P5XBinary::namedResourceList[i], size);
        PresetData preset;

        if (auto xml = juce::parseXML (juce::String::fromUTF8 (data, size)); xml != nullptr && file::fromXml (*xml, preset))
            factory.emplace_back (original, std::move (preset));
        else
            jassertfalse; // a malformed factory preset
    }

    std::sort (factory.begin(), factory.end(), [] (auto& a, auto& b) { return a.first < b.first; });

    for (auto& [fileName, preset] : factory)
    {
        Entry e;
        e.name = preset.name;
        e.category = preset.category;
        e.factory = true;
        e.data = std::move (preset);
        entries.push_back (std::move (e));
    }

    numFactory = (int) entries.size();
    refreshUserPresets();
}

juce::File PresetManager::userPresetDir()
{
    return paths::appDataDir().getChildFile ("Presets");
}

juce::String PresetManager::sanitiseName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).trim().substring (0, 64);
}

void PresetManager::refreshUserPresets()
{
    entries.resize ((size_t) numFactory);
    auto files = userPresetDir().findChildFiles (juce::File::findFiles, false, "*" + kExtension);
    std::vector<Entry> user;

    for (const auto& f : files)
    {
        Entry e;
        e.file = f;
        e.name = f.getFileNameWithoutExtension();
        user.push_back (std::move (e));
    }

    std::sort (user.begin(), user.end(), [] (const Entry& a, const Entry& b) { return a.name.compareNatural (b.name) < 0; });

    for (auto& e : user)
        entries.push_back (std::move (e));

    // Keep pointing at the current preset if its position moved.
    if (currentIndex < 0 || currentIndex >= getNumPresets() || entries[(size_t) currentIndex].name != currentName)
    {
        currentIndex = -1;

        for (int i = 0; i < getNumPresets(); ++i)
            if (entries[(size_t) i].name == currentName)
            {
                currentIndex = i;
                break;
            }
    }
}

void PresetManager::apply (const PresetData& data)
{
    // One gesture per param, then CC pickups re-arm (afterLoad). Voices keep playing (09 § Preset list).
    ScopedApply scope (*this);

    for (auto* p : params)
    {
        if (p->getParameterID() == params::id::bendRange)
            continue; // a preset never changes the bend range

        p->beginChangeGesture();
        p->setValueNotifyingHost (file::normalisedValueFor (data, *p));
        p->endChangeGesture();
    }
}

bool PresetManager::load (int index)
{
    if (index < 0 || index >= getNumPresets())
        return false;

    const auto& e = entries[(size_t) index];
    PresetData data;

    if (e.factory)
    {
        data = e.data;
    }
    else
    {
        auto xml = juce::parseXML (e.file);

        if (xml == nullptr || ! file::fromXml (*xml, data))
            return false;
    }

    apply (data);
    currentIndex = index;
    currentName = e.name;
    edited.store (false);

    if (afterLoad)
        afterLoad();

    return true;
}

void PresetManager::step (int delta)
{
    refreshUserPresets();
    const int n = getNumPresets();

    if (n == 0)
        return;

    const int from = currentIndex >= 0 ? currentIndex : (delta > 0 ? -1 : 0);
    load (((from + delta) % n + n) % n); // wraps around the combined list
}

PresetManager::SaveResult PresetManager::saveUserPreset (const juce::String& rawName, bool overwrite)
{
    const auto name = sanitiseName (rawName);

    if (name.isEmpty())
        return SaveResult::invalidName;

    const auto dir = userPresetDir();
    const auto target = dir.getChildFile (name + kExtension);

    if (target.existsAsFile() && ! overwrite)
        return SaveResult::exists;

    if (! dir.createDirectory())
        return SaveResult::failed;

    if (! file::toXml (file::capture (params, name, {}))->writeTo (target))
        return SaveResult::failed;

    currentName = name;
    currentIndex = -1;
    refreshUserPresets(); // finds the new entry's index
    edited.store (false);
    return SaveResult::saved;
}

void PresetManager::markEdited() noexcept
{
    if (! applying.load (std::memory_order_relaxed))
        edited.store (true, std::memory_order_relaxed);
}

void PresetManager::restore (const juce::String& name, int index, bool wasEdited)
{
    currentName = name.isNotEmpty() ? name : juce::String ("Init");
    currentIndex = index;
    refreshUserPresets(); // checks the index still holds that name, else looks the name up
    edited.store (wasEdited);
}

void PresetManager::resetToInit()
{
    currentName = numFactory > 0 ? entries.front().name : juce::String ("Init");
    currentIndex = numFactory > 0 ? 0 : -1;
    edited.store (false);
}
} // namespace p5x::presets
