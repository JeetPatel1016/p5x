// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include "ui/PanelAssets.h"
#include "ui/PanelControls.h"
#include "ui/PanelKeyboard.h"

#include <juce_gui_basics/juce_gui_basics.h>

class P5XAudioProcessor;

namespace p5x::ui
{
// The instrument panel at base size (2034 x 1021; 08-ui.md § Tech): the rendered panel image, every
// control placed from layout.json, and the code-drawn overlays (preset display, CPU %, MIDI light,
// settings gear, Voices count, learn ring and learn status). The editor scales it with a transform.
class MainPanel final : public juce::Component
{
public:
    explicit MainPanel (P5XAudioProcessor& processor);
    ~MainPanel() override;

    std::function<void()> onSettings, onToggleDebug;
    std::function<bool()> isDebugOpen;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;

    // 30 Hz from the editor: MIDI light, CPU, learn ring and status, held keys (08-ui.md § Tech).
    void tick();

    // Learn status replaces the printed subtitle while non-empty.
    void setLearnStatus (const juce::String& text);

    const std::vector<std::unique_ptr<ParamControl>>& getControls() const noexcept { return controls; }

private:
    class Gear;

    void drawPresetDisplay (juce::Graphics& g) const;
    void savePreset();
    void askToReplace (const juce::String& name);
    juce::Rectangle<float> area (const char* id) const;

    P5XAudioProcessor& processor;
    juce::SharedResourcePointer<PanelImages> images;
    const PanelLayout& layout;

    std::vector<std::unique_ptr<ParamControl>> controls;
    ImageButton* voicesButton = nullptr;
    std::unique_ptr<PanelButton> presetPrev, presetNext, presetSave, debugButton;
    std::unique_ptr<Gear> gear;
    std::unique_ptr<PanelWheel> pitchWheel, modWheel;
    std::unique_ptr<PanelKeyboard> keyboard;

    juce::Colour subtitleBackground;
    juce::String learnStatus, cpuText;
    bool midiLit = false;
    bool debugWasOpen = false;
    int lastWaiting = -1;
    uint32_t lastMidiActivity = 0;
    double ledOffAtMs = 0.0;
    juce::String shownPreset; // number, name and edited flag last drawn
    std::unique_ptr<juce::AlertWindow> dialog;
};
} // namespace p5x::ui
