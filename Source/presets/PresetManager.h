// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>
#include <functional>
#include <vector>

namespace p5x::presets
{
// One preset's contents: values in real units by parameter ID (09-presets-and-state.md § Preset file format).
struct PresetData
{
    juce::String name, author, category;
    std::vector<std::pair<juce::String, juce::String>> values; // id → value text as written in the file
};

// .p5xpreset reading and writing. Bool params are 0/1, Choice params their option label, everything else
// real units; bend_range is never written and ignored when read (DECISIONS.md 2026-11-30).
namespace file
{
std::unique_ptr<juce::XmlElement> toXml (const PresetData& preset);
bool fromXml (const juce::XmlElement& xml, PresetData& preset); // false when it isn't a P5X preset
PresetData capture (const std::vector<juce::RangedAudioParameter*>& params, const juce::String& name, const juce::String& category);

// The normalised value a preset gives `param`: its entry when present and readable, else the default.
float normalisedValueFor (const PresetData& preset, juce::RangedAudioParameter& param);
} // namespace file

// The preset list and the current preset (09 § Preset list). Message thread only, except markEdited().
// Factory presets 000–039 come from BinaryData; user presets from %APPDATA%/P5X/Presets, sorted by
// name, from 040 on.
class PresetManager
{
public:
    struct Entry
    {
        juce::String name, category;
        bool factory = false;
        juce::File file;      // user presets
        PresetData data;      // factory presets (parsed once)
    };

    // `params` in host order. `afterLoad` runs after a load (the processor re-arms CC pickups).
    PresetManager (std::vector<juce::RangedAudioParameter*> params, std::function<void()> afterLoad);

    void refreshUserPresets();
    int getNumPresets() const noexcept { return (int) entries.size(); }
    int getNumFactoryPresets() const noexcept { return numFactory; }
    const Entry& getEntry (int index) const { return entries[(size_t) index]; }

    bool load (int index);
    void next() { step (1); }
    void previous() { step (-1); }

    enum class SaveResult { saved, exists, invalidName, failed };
    // Writes a user preset; an existing user preset of that name is only replaced when `overwrite`.
    SaveResult saveUserPreset (const juce::String& name, bool overwrite);
    static juce::File userPresetDir();
    static juce::String sanitiseName (const juce::String& name);

    // Current preset (shown on the panel; saved in the plugin state).
    int getCurrentIndex() const noexcept { return currentIndex; } // −1 when the name isn't in the list
    juce::String getCurrentName() const { return currentName; }
    bool isEdited() const noexcept { return edited.load (std::memory_order_relaxed); }
    void markEdited() noexcept;            // any thread: a parameter changed
    void restore (const juce::String& name, int index, bool wasEdited); // from plugin state
    void resetToInit();

    // Set while a load or state restore writes parameters, so those changes don't mark the preset edited.
    bool isApplying() const noexcept { return applying.load (std::memory_order_relaxed); }
    struct ScopedApply
    {
        explicit ScopedApply (PresetManager& m) : manager (m) { manager.applying.store (true); }
        ~ScopedApply() { manager.applying.store (false); }
        PresetManager& manager;
    };

private:
    void step (int delta);
    void apply (const PresetData& data);

    std::vector<juce::RangedAudioParameter*> params;
    std::function<void()> afterLoad;
    std::vector<Entry> entries;
    int numFactory = 0;

    int currentIndex = 0;
    juce::String currentName { "Init" };
    std::atomic<bool> edited { false }, applying { false };
};
} // namespace p5x::presets
