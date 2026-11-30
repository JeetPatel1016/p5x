// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "PluginEditor.h"
#include "debug/DebugConsole.h"
#include "standalone/SettingsDialog.h"

using namespace p5x;

// A plain top-level window for the Debug console and Settings dialog (flat, code-drawn: 08-ui.md).
class P5XAudioProcessorEditor::ToolWindow : public juce::DocumentWindow
{
public:
    ToolWindow (const juce::String& title, juce::LookAndFeel& lnf, std::function<void()> onCloseToUse)
        : DocumentWindow (title, ui::colours::panelBg, DocumentWindow::closeButton), onClose (std::move (onCloseToUse))
    {
        setLookAndFeel (&lnf);
        setUsingNativeTitleBar (true);
    }

    ~ToolWindow() override { setLookAndFeel (nullptr); }

    void closeButtonPressed() override
    {
        if (onClose)
            onClose();
    }

private:
    std::function<void()> onClose;
};

//==================================================================================================
P5XAudioProcessorEditor::P5XAudioProcessorEditor (P5XAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p), panel (p)
{
    // Read the saved scale first: setting resize limits below resizes, and resized() stores the scale.
    const float scale = juce::jlimit (kMinScale, kMaxScale, processor.getWindowScale());

    setLookAndFeel (&lookAndFeel);
    tooltips.setLookAndFeel (&lookAndFeel);

    panel.onSettings = [this] { showSettings(); };
    panel.onToggleDebug = [this] { setDebugConsoleVisible (consoleWindow == nullptr); };
    panel.isDebugOpen = [this] { return consoleWindow != nullptr; };
    addAndMakeVisible (panel);

    processor.onLearnCommitted = [this] (const midi::MidiLearn::LearnCommit& commit)
    {
        const auto name = processor.getParameterByIndex (commit.paramIndex)->getName (64);
        learnedText = name + juce::String (juce::CharPointer_UTF8 (" \xe2\x86\x90 CC ")) + juce::String (commit.cc);
        learnedUntilMs = juce::Time::getMillisecondCounterHiRes() + 2000.0;
    };

    // 50 %–100 % of the base size, fixed aspect ratio (08-ui.md § Tech).
    const int baseW = panel.getWidth(), baseH = panel.getHeight();
    setResizable (true, true);
    setResizeLimits (juce::roundToInt ((float) baseW * kMinScale), juce::roundToInt ((float) baseH * kMinScale), baseW, baseH);
    getConstrainer()->setFixedAspectRatio ((double) baseW / (double) baseH);

    setWantsKeyboardFocus (true);
    setSize (juce::roundToInt ((float) baseW * scale), juce::roundToInt ((float) baseH * scale));
    startTimerHz (30);
}

P5XAudioProcessorEditor::~P5XAudioProcessorEditor()
{
    stopTimer();
    processor.onLearnCommitted = nullptr;
    consoleWindow.reset();
    settingsWindow.reset();
    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void P5XAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::colours::panelBg); // only seen for a pixel at the edges while resizing
}

void P5XAudioProcessorEditor::resized()
{
    const float scale = (float) getWidth() / (float) panel.getWidth();
    panel.setTransform (juce::AffineTransform::scale (scale));
    processor.setWindowScale (scale); // saved per instance (09-presets-and-state.md)
}

bool P5XAudioProcessorEditor::keyPressed (const juce::KeyPress& key)
{
    // Esc cancels a waiting MIDI Learn (07-midi.md § Flow).
    if (key == juce::KeyPress::escapeKey && processor.getMidiLearn().getWaitingParam() >= 0)
    {
        processor.getMidiLearn().cancelLearn();
        P5X_LOG (Info, Learn, processor.getInstanceId(), "Learn cancelled");
        return true;
    }

    return false;
}

void P5XAudioProcessorEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const int waiting = processor.getMidiLearn().getWaitingParam();
    juce::String status;

    if (waiting >= 0)
        status = juce::String (juce::CharPointer_UTF8 ("Waiting for CC\xe2\x80\xa6 \xc2\xb7 "))
               + processor.getParameterByIndex (waiting)->getName (64)
               + "\nEsc to cancel";
    else if (now < learnedUntilMs)
        status = learnedText;

    panel.setLearnStatus (status);
    panel.tick();
}

void P5XAudioProcessorEditor::setDebugConsoleVisible (bool visible)
{
    if (! visible)
    {
        consoleWindow.reset();
        return;
    }

    if (consoleWindow == nullptr)
    {
        consoleWindow = std::make_unique<ToolWindow> ("P5X Debug", lookAndFeel,
                                                      [this] { juce::MessageManager::callAsync ([safe = SafePointer<P5XAudioProcessorEditor> (this)]
                                                                                              {
                                                                                                  if (safe != nullptr)
                                                                                                      safe->setDebugConsoleVisible (false);
                                                                                              }); });
        consoleWindow->setContentOwned (new debug::DebugConsole (processor), true);
        consoleWindow->setResizable (true, false);
        consoleWindow->centreWithSize (consoleWindow->getWidth(), consoleWindow->getHeight());
    }

    consoleWindow->setVisible (true);
    consoleWindow->toFront (true);
}

void P5XAudioProcessorEditor::showSettings()
{
    if (settingsWindow == nullptr)
    {
        settingsWindow = std::make_unique<ToolWindow> ("P5X Settings", lookAndFeel,
                                                       [this] { juce::MessageManager::callAsync ([safe = SafePointer<P5XAudioProcessorEditor> (this)]
                                                                                               {
                                                                                                   if (safe != nullptr)
                                                                                                       safe->settingsWindow.reset();
                                                                                               }); });
        auto dialog = std::make_unique<standalone::SettingsDialog> (processor);
        dialog->onClose = [this]
        {
            juce::MessageManager::callAsync ([safe = SafePointer<P5XAudioProcessorEditor> (this)]
                                             {
                                                 if (safe != nullptr)
                                                     safe->settingsWindow.reset();
                                             });
        };
        settingsWindow->setContentOwned (dialog.release(), true);
        settingsWindow->centreWithSize (settingsWindow->getWidth(), settingsWindow->getHeight());
    }

    settingsWindow->setVisible (true);
    settingsWindow->toFront (true);
}
