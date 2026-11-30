// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include "PluginProcessor.h"
#include "ui/LookAndFeelP5X.h"
#include "ui/MainPanel.h"

#include <juce_audio_processors/juce_audio_processors.h>

// The instrument panel (08-ui.md): MainPanel at base size 2034 x 1021, scaled by an AffineTransform.
// The window opens at the instance's saved scale (70 % for a new one) and resizes 50 %–100 % with a
// fixed aspect ratio.
class P5XAudioProcessorEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit P5XAudioProcessorEditor (P5XAudioProcessor&);
    ~P5XAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    void showSettings();
    void setDebugConsoleVisible (bool visible);

    p5x::ui::MainPanel& getPanel() noexcept { return panel; }

    static constexpr float kMinScale = 0.5f, kMaxScale = 1.0f, kDefaultScale = 0.7f;

private:
    class ToolWindow;

    void timerCallback() override;

    P5XAudioProcessor& processor;
    p5x::ui::LookAndFeelP5X lookAndFeel;
    p5x::ui::MainPanel panel;
    juce::TooltipWindow tooltips { this, 500 };

    std::unique_ptr<ToolWindow> consoleWindow, settingsWindow;

    juce::String learnedText;
    double learnedUntilMs = 0.0;
};
