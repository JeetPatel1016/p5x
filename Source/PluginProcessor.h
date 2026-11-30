// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#pragma once

#include "debug/LogService.h"
#include "debug/Telemetry.h"
#include "dsp/NoteStack.h"
#include "dsp/OutputStage.h"
#include "dsp/Smoother.h"
#include "dsp/Voice.h"
#include "dsp/VoiceAllocator.h"
#include "dsp/WheelModSource.h"
#include "midi/MidiHandler.h"
#include "midi/MidiLearn.h"

#include <cmath>
#include "midi/MidiMonitor.h"
#include "params/ParameterIDs.h"
#include "presets/PresetManager.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

#include <array>
#include <atomic>
#include <deque>
#include <functional>

class P5XAudioProcessor final : public juce::AudioProcessor,
                                private juce::AudioProcessorParameter::Listener,
                                private juce::Timer,
                                private p5x::midi::MidiSink,
                                private p5x::midi::ParamValueSource
{
public:
    static constexpr int kMaxVoices = 10;
    static constexpr int kMonitorHistory = 200;
    static constexpr int kOversamplingNormal = 2, kOversamplingHq = 4; // 00-architecture.md § Oversampling

    // The Standalone app gets a stereo input bus for "Route input into filter"; the VST3 is output-only.
    P5XAudioProcessor();
    explicit P5XAudioProcessor (bool withInputBus);
    ~P5XAudioProcessor() override;

    //==============================================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==============================================================================================
    // Message-thread API for the editor, settings dialog, debug console and Standalone app.
    juce::AudioProcessorValueTreeState& getValueTreeState() noexcept { return apvts; }
    p5x::midi::MidiLearn& getMidiLearn() noexcept { return midiLearn; }
    p5x::debug::LogService& getLogService() noexcept { return *logService; }
    uint16_t getInstanceId() const noexcept { return instanceId; }

    juce::RangedAudioParameter* getParameterByIndex (int index) const noexcept;
    int getParameterIndex (const juce::String& paramId) const noexcept;

    // Latest telemetry (returns the previous snapshot when nothing new arrived).
    p5x::debug::TelemetrySnapshot getTelemetry();
    uint32_t getMidiActivityCount() const noexcept { return midiActivity.load (std::memory_order_relaxed); }
    bool isNoteHeld (int note) const noexcept;
    // Held, or released while the sustain pedal holds it: the panel keyboard shows these down (08-ui.md).
    bool isNoteShownDown (int note) const noexcept;
    // Last pitch bend (−1…+1) and mod wheel (0…1) from any source, for the panel wheels.
    float getPitchWheelPosition() const noexcept { return pitchWheelPosition.load (std::memory_order_relaxed); }
    float getModWheelPosition() const noexcept { return modWheelPosition.load (std::memory_order_relaxed); }
    const std::deque<p5x::midi::MonitorEvent>& getMonitorHistory() const noexcept { return monitorHistory; }
    uint64_t getMonitorEventCount() const noexcept { return monitorEventCount; }

    // On-screen keyboard, wheels and computer keyboard: sent on the active MIDI channel so the
    // channel filter never drops them.
    void injectMidi (const juce::MidiMessage& message);
    void injectNoteOn (int note, int velocity);
    void injectNoteOff (int note);

    void panic() noexcept { panicRequested.store (true); }
    void startTestTone() noexcept { testToneRequested.store (true); }

    // Standalone "Route input into filter" (10-debug-and-harness.md): off at launch, never saved.
    bool hasInputBus() const noexcept { return inputBusEnabled; }
    bool isRoutingInput() const noexcept { return routeInput.load(); }
    void setRouteInput (bool on);

    // State-only settings (01-parameters.md § State-only).
    int getMidiChannel() const noexcept { return midiChannel.load(); }
    void setMidiChannel (int channel);
    p5x::midi::Takeover getTakeover() const noexcept { return midiLearn.getTakeover(); }
    void setTakeover (p5x::midi::Takeover mode) { midiLearn.setTakeover (mode); }
    bool isHqMode() const noexcept { return hqMode.load(); }
    int getOversamplingFactor() const noexcept { return oversampling; } // in effect since the last prepareToPlay
    void setHqMode (bool on) { hqMode.store (on); }
    bool isProgramChangeEnabled() const noexcept { return programChangeEnabled.load(); }
    void setProgramChangeEnabled (bool on) { programChangeEnabled.store (on); }
    // Editor scale, 0.5–1.0 of the 2034 x 1021 base, 0.7 for a new instance (08-ui.md § Tech).
    float getWindowScale() const noexcept { return windowScale.load(); }
    void setWindowScale (float scale) noexcept { windowScale.store (clampWindowScale (scale)); }
    static float clampWindowScale (double scale) noexcept { return (float) juce::jlimit (0.5, 1.0, std::isfinite (scale) ? scale : 0.7); }
    uint64_t getSeed() const noexcept { return seed.load(); }

    // Presets (09-presets-and-state.md): message thread only.
    p5x::presets::PresetManager& getPresetManager() noexcept { return *presetManager; }

    // Debug console "Dump state" (10-debug-and-harness.md): writes %APPDATA%/P5X/dumps/p5x-dump-<timestamp>.txt.
    juce::File dumpState();
    juce::String createStateDump();

    // Global files in %APPDATA%/P5X (09-presets-and-state.md).
    void saveSettingsAsDefault();
    bool saveMidiMapAsDefault();
    void clearMidiMap();

    // MIDI Learn events for the editor (message thread).
    std::function<void (const p5x::midi::MidiLearn::LearnCommit&)> onLearnCommitted;

    // The 60 Hz message-thread work: MIDI Learn commits and host updates, MIDI monitor history.
    // Called by the timer; public so tests can run it without a message loop.
    void serviceMessageThread();

private:
    //==============================================================================================
    // MidiSink (audio thread)
    void noteOn (int note, int velocity) override;
    void noteOff (int note) override;
    void sustainPedal (bool down) override;
    void allSoundOff() override;
    void allNotesOff() override;
    void resetAllControllers() override;
    void pitchBend (int value14) override;
    void modWheel (int value) override;
    void channelPressure (int value) override;
    void polyPressure (int note, int value) override;
    void controlChange (int cc, int value) override;
    void programChange (int program) override;

    // ParamValueSource (audio thread)
    float getNormalised (int paramIndex) const noexcept override;

    // AudioProcessorParameter::Listener (any thread)
    void parameterValueChanged (int parameterIndex, float newValue) override;
    void parameterGestureChanged (int, bool) override {}

    void timerCallback() override { serviceMessageThread(); }

    //==============================================================================================
    // Parameters the engine reads, and the ones smoothed per internal sample (01-parameters.md).
    enum Smoothed
    {
        sPitchOffset,
        sPwA,
        sPwB,
        sFineB,
        sMixA,
        sMixB,
        sMixNoise,
        sCutoff,
        sResonance,
        sEnvAmount,
        sFilterSustain,
        sAmpSustain,
        sMasterTune,
        sPmFilterEnv,
        sPmOscB,
        sWheelAmount,
        sWheelSource,
        sChannelPressure,
        sVintage,
        kNumSmoothed
    };

    struct Indices
    {
        int oscAFreq, oscASaw, oscAPulse, oscAPw, oscASync;
        int oscBFreq, oscBFine, oscBSaw, oscBTri, oscBPulse, oscBPw, oscBLoFreq, oscBKbd;
        int mixOscA, mixOscB, mixNoise;
        int fltCutoff, fltRes, fltEnvAmt, fltKbd;
        int fenvAttack, fenvDecay, fenvSustain, fenvRelease;
        int aenvAttack, aenvDecay, aenvSustain, aenvRelease;
        int pmFiltEnv, pmOscB, pmDestFreqA, pmDestPwA, pmDestFilter;
        int lfoRate, lfoShape;
        int wmMix, wmDestFreqA, wmDestFreqB, wmDestPwA, wmDestPwB, wmDestFilter;
        int masterTune, masterVolume, bendRange, perfVoices;
        int perfGlide, perfVintage, perfUnison, perfVelocity, perfAftertouch;
    };

    void handleMidiEvent (const uint8_t* data, int size);
    void readBlockParameters() noexcept;
    void render (juce::AudioBuffer<float>& buffer, int start, int end, bool routing);
    void pushTelemetry (int numSamples, double elapsedSeconds);
    float effectiveValue (int paramIndex) noexcept; // real units, honouring MIDI Learn overrides
    bool effectiveBool (int paramIndex) noexcept { return effectiveValue (paramIndex) >= 0.5f; }
    void applyVoiceCountIfIdle();
    void setUnisonMode (bool on);
    void applyUnisonVoices() noexcept;
    void unisonFallBack();
    void setHeld (int note, bool held) noexcept;
    int measureDownsamplerLatency (int maxBlock) const;

    void resetToDefaults();
    void readSettingsElement (const juce::XmlElement& settings, bool includeScale);
    std::unique_ptr<juce::XmlElement> createSettingsElement (bool includeScale) const;
    void loadGlobalDefaults();

    //==============================================================================================
    juce::SharedResourcePointer<p5x::debug::LogService> logService;
    const uint16_t instanceId;
    const bool inputBusEnabled;

    juce::AudioProcessorValueTreeState apvts;
    std::array<juce::RangedAudioParameter*, p5x::params::kNumParameters> params {};
    Indices idx {};

    p5x::midi::MidiLearn midiLearn;
    p5x::midi::MidiHandler midiHandler;
    p5x::midi::MidiMonitorFifo monitorFifo;
    std::deque<p5x::midi::MonitorEvent> monitorHistory;
    uint64_t monitorEventCount = 0;

    // Audio thread state
    std::array<p5x::dsp::Voice, kMaxVoices> voices;
    p5x::dsp::VoiceAllocator<p5x::dsp::Voice, kMaxVoices> allocator { voices };
    p5x::dsp::VoiceInputs voiceInputs;

    // Internal-rate smoothers and their per-sample arrays (length = 2 × chunk capacity).
    p5x::dsp::LinearSmoother bendSmoother, tuneSmoother, pwASmoother, pwBSmoother, fineBSmoother, mixASmoother,
        mixBSmoother, mixNoiseSmoother, resSmoother, envAmtSmoother, fSustainSmoother, aSustainSmoother,
        pmFilterEnvSmoother, pmOscBSmoother, wheelSmoother, channelPressureSmoother, vintageSmoother;
    p5x::dsp::LogSmoother cutoffSmoother;
    p5x::dsp::WheelModSource wheelModSource; // host rate, interpolated up
    std::array<std::vector<float>, kNumSmoothed> smoothed;

    // Host-rate output stage.
    p5x::dsp::LinearSmoother volumeSmoother;
    p5x::dsp::DcBlocker dcBlocker;
    std::vector<float> hostScratch, zeros;
    std::unique_ptr<juce::dsp::Oversampling<float>> downsampler, inputUpsampler;

    double hostRate = 48000.0, internalRate = 96000.0;
    int chunkCapacity = 0;
    float bendNormalised = 0.0f; // −1 … +1
    float modWheelValue = 0.0f;
    int oversampling = kOversamplingNormal; // 2, or 4 in HQ mode (applied at prepareToPlay)

    // Unison (06-voices.md § Unison) and glide.
    p5x::dsp::NoteStack unisonStack;
    bool unisonActive = false, pedalDown = false;
    int unisonNote = -1;
    float unisonVelocity = 1.0f;
    double glideSeconds = 0.0;
    double testTonePhase = 0.0;
    int testToneRemaining = 0;
    float cpuSmoothed = 0.0f;
    std::array<float, p5x::debug::kScopeSamples> scopeRing {}; // last output samples, for the scope
    int scopeWrite = 0;
    uint32_t xruns = 0;

    // Cross-thread
    juce::AbstractFifo injectFifo { 256 };
    std::array<std::array<uint8_t, 3>, 256> injectBuffer {};
    std::array<std::atomic<uint64_t>, 2> heldNotes {}, sustainedNotes {};
    std::atomic<float> pitchWheelPosition { 0.0f }, modWheelPosition { 0.0f };
    std::atomic<uint32_t> midiActivity { 0 };
    std::atomic<bool> panicRequested { false }, testToneRequested { false }, routeInput { false };
    p5x::debug::TripleBuffer<p5x::debug::TelemetrySnapshot> telemetry;
    p5x::debug::TelemetrySnapshot lastTelemetry;

    // State-only settings
    std::atomic<int> midiChannel { 0 };
    std::atomic<bool> hqMode { false }, programChangeEnabled { false };
    std::atomic<float> windowScale { 0.7f };
    std::atomic<uint64_t> seed { 0 };
    std::unique_ptr<p5x::presets::PresetManager> presetManager;
    std::atomic<int> pendingProgram { -1 }; // Program Change from the audio thread, loaded on the message thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (P5XAudioProcessor)
};
