// P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#include "PluginProcessor.h"
#include "AppPaths.h"
#include "PluginEditor.h"
#include "params/ParameterLayout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <random>

using namespace p5x;

namespace
{
constexpr int kStateVersion = 1;
constexpr float kTestToneGain = 0.25118864f; // −12 dBFS (10-debug-and-harness.md § Settings dialog)

std::vector<midi::ParamDescriptor> makeDescriptors (juce::AudioProcessorValueTreeState& state)
{
    std::vector<midi::ParamDescriptor> out;

    for (const auto* id : params::kAllIds)
    {
        auto* p = state.getParameter (id);
        jassert (p != nullptr);

        midi::ParamDescriptor d;
        d.id = id;
        d.name = p->getName (64);

        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
        {
            d.kind = midi::ParamKind::Bool;
        }
        else if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (p))
        {
            d.kind = midi::ParamKind::Choice;
            d.numSteps = choice->choices.size();
        }
        else if (auto* intParam = dynamic_cast<juce::AudioParameterInt*> (p))
        {
            d.kind = midi::ParamKind::Int;
            d.numSteps = intParam->getRange().getLength() + 1;
        }

        out.push_back (d);
    }

    return out;
}

uint64_t makeSeed()
{
    // Not DSP: the seed itself may come from the OS; everything after it is deterministic.
    std::random_device device;
    const uint64_t high = device(), low = device();
    return (high << 32) ^ low ^ (uint64_t) juce::Time::getHighResolutionTicks();
}

bool isNumber (const juce::String& text)
{
    const auto t = text.trim();
    return t.isNotEmpty() && t.containsOnly ("0123456789.-+eE") && std::isfinite (t.getDoubleValue());
}

int messageSize (uint8_t status) noexcept
{
    const int type = status & 0xF0;
    return (type == 0xC0 || type == 0xD0) ? 2 : 3;
}
} // namespace

//==================================================================================================
P5XAudioProcessor::P5XAudioProcessor()
    : P5XAudioProcessor (juce::JUCEApplicationBase::isStandaloneApp())
{
}

P5XAudioProcessor::P5XAudioProcessor (bool withInputBus)
    : AudioProcessor (withInputBus ? BusesProperties()
                                         .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                         .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                   : BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      instanceId (debug::nextInstanceId()),
      inputBusEnabled (withInputBus),
      apvts (*this, nullptr, "PARAMETERS", params::createParameterLayout()),
      midiLearn (makeDescriptors (apvts))
{
    for (size_t i = 0; i < params::kAllIds.size(); ++i)
    {
        params[i] = apvts.getParameter (params::kAllIds[i]);
        jassert (params[i] != nullptr && params[i]->getParameterIndex() == (int) i);
        params[i]->addListener (this);
    }

    presetManager = std::make_unique<presets::PresetManager> (
        std::vector<juce::RangedAudioParameter*> (params.begin(), params.end()),
        [this] { midiLearn.armAllPickups(); }); // a preset load re-arms CC pickups (07-midi.md § Takeover)

    using namespace params::id;
    auto at = [this] (const char* id) { return getParameterIndex (id); };
    idx = { at (oscAFreq), at (oscASaw), at (oscAPulse), at (oscAPw), at (oscASync),
            at (oscBFreq), at (oscBFine), at (oscBSaw), at (oscBTri), at (oscBPulse), at (oscBPw), at (oscBLoFreq),
            at (oscBKbd),
            at (mixOscA), at (mixOscB), at (mixNoise),
            at (fltCutoff), at (fltRes), at (fltEnvAmt), at (fltKbd),
            at (fenvAttack), at (fenvDecay), at (fenvSustain), at (fenvRelease),
            at (aenvAttack), at (aenvDecay), at (aenvSustain), at (aenvRelease),
            at (pmFiltEnv), at (pmOscB), at (pmDestFreqA), at (pmDestPwA), at (pmDestFilter),
            at (lfoRate), at (lfoShape),
            at (wmMix), at (wmDestFreqA), at (wmDestFreqB), at (wmDestPwA), at (wmDestPwB), at (wmDestFilter),
            at (masterTune), at (masterVolume), at (bendRange), at (perfVoices),
            at (perfGlide), at (perfVintage), at (perfUnison), at (perfVelocity), at (perfAftertouch) };

    seed.store (makeSeed());
    loadGlobalDefaults();

    P5X_LOG (Info, State, instanceId, "P5X %s instance #%d created", JucePlugin_VersionString, (int) instanceId);
    startTimerHz (60);
}

P5XAudioProcessor::~P5XAudioProcessor()
{
    stopTimer();

    for (auto* p : params)
        p->removeListener (this);

    P5X_LOG (Info, State, instanceId, "Instance #%d destroyed", (int) instanceId);
}

juce::RangedAudioParameter* P5XAudioProcessor::getParameterByIndex (int index) const noexcept
{
    return (index >= 0 && index < params::kNumParameters) ? params[(size_t) index] : nullptr;
}

int P5XAudioProcessor::getParameterIndex (const juce::String& paramId) const noexcept
{
    for (size_t i = 0; i < params::kAllIds.size(); ++i)
        if (paramId == params::kAllIds[i])
            return (int) i;

    return -1;
}

//==================================================================================================
namespace
{
std::unique_ptr<juce::dsp::Oversampling<float>> makeOversampler (int factor, int maxBlock)
{
    // 00-architecture.md § Oversampling: polyphase IIR, max quality, one channel (mono internally).
    auto os = std::make_unique<juce::dsp::Oversampling<float>> (
        1, factor == 4 ? 2 : 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, false); // 2^stages
    os->initProcessing ((size_t) maxBlock);
    return os;
}
} // namespace

int P5XAudioProcessor::measureDownsamplerLatency (int maxBlock) const
{
    // Voices generate at the high rate directly, so only the downsampling half of the oversampler is
    // in the signal path: measure its impulse response peak rather than using the up+down figure.
    auto probe = makeOversampler (oversampling, maxBlock);
    const int n = juce::jmin (maxBlock, 64);
    std::vector<float> in ((size_t) n, 0.0f), out ((size_t) n, 0.0f);

    const float* inPtr = in.data();
    auto upBlock = probe->processSamplesUp (juce::dsp::AudioBlock<const float> (&inPtr, 1, (size_t) n));
    upBlock.clear();
    upBlock.setSample (0, 0, 1.0f);

    float* outPtr = out.data();
    juce::dsp::AudioBlock<float> outBlock (&outPtr, 1, (size_t) n);
    probe->processSamplesDown (outBlock);

    int peak = 0;

    for (int i = 1; i < n; ++i)
        if (std::abs (out[(size_t) i]) > std::abs (out[(size_t) peak]))
            peak = i;

    return peak;
}

void P5XAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    oversampling = hqMode.load() ? kOversamplingHq : kOversamplingNormal; // 06-voices.md § Oversampling modes
    internalRate = hostRate * oversampling;

    // Rendering runs in chunks of this size, so any host block size works (00-architecture.md).
    chunkCapacity = juce::jmax (64, samplesPerBlock);
    hostScratch.assign ((size_t) chunkCapacity, 0.0f);
    zeros.assign ((size_t) chunkCapacity, 0.0f);

    for (auto& array : smoothed)
        array.assign ((size_t) (chunkCapacity * oversampling), 0.0f);

    downsampler = makeOversampler (oversampling, chunkCapacity);
    inputUpsampler = inputBusEnabled ? makeOversampler (oversampling, chunkCapacity) : nullptr;
    setLatencySamples (measureDownsamplerLatency (chunkCapacity));

    const auto voiceSeed = seed.load();

    for (size_t i = 0; i < voices.size(); ++i)
        voices[i].prepare (internalRate, voiceSeed, (int) i, oversampling);

    allocator.reset();
    heldNotes[0].store (0);
    heldNotes[1].store (0);

    // Smoothing times from 01-parameters.md; they run at the internal rate.
    for (auto* s : { &pwASmoother, &pwBSmoother, &fineBSmoother, &mixASmoother, &mixBSmoother, &mixNoiseSmoother,
                     &resSmoother, &envAmtSmoother, &fSustainSmoother, &aSustainSmoother, &tuneSmoother,
                     &pmFilterEnvSmoother, &pmOscBSmoother, &wheelSmoother, &channelPressureSmoother,
                     &vintageSmoother })
        s->prepare (internalRate, 20.0); // mod wheel and aftertouch: Lin 20 (05-modulation.md)

    bendSmoother.prepare (internalRate, 5.0); // 07-midi.md: pitch bend Lin 5 ms
    cutoffSmoother.prepare (internalRate, 20.0);
    volumeSmoother.prepare (hostRate, 20.0);
    dcBlocker.prepare (hostRate);
    wheelModSource.prepare (hostRate, oversampling, voiceSeed);

    readBlockParameters();
    wheelModSource.resetSmoothing (effectiveValue (idx.lfoRate), effectiveValue (idx.wmMix));
    pmFilterEnvSmoother.reset (effectiveValue (idx.pmFiltEnv));
    pmOscBSmoother.reset (effectiveValue (idx.pmOscB));
    wheelSmoother.reset (modWheelValue);
    channelPressureSmoother.reset (channelPressureSmoother.getTarget());
    vintageSmoother.reset (effectiveValue (idx.perfVintage));
    pwASmoother.reset (effectiveValue (idx.oscAPw));
    pwBSmoother.reset (effectiveValue (idx.oscBPw));
    fineBSmoother.reset (effectiveValue (idx.oscBFine));
    mixASmoother.reset (effectiveValue (idx.mixOscA));
    mixBSmoother.reset (effectiveValue (idx.mixOscB));
    mixNoiseSmoother.reset (effectiveValue (idx.mixNoise));
    cutoffSmoother.reset (effectiveValue (idx.fltCutoff));
    resSmoother.reset (effectiveValue (idx.fltRes));
    envAmtSmoother.reset (effectiveValue (idx.fltEnvAmt));
    fSustainSmoother.reset (effectiveValue (idx.fenvSustain));
    aSustainSmoother.reset (effectiveValue (idx.aenvSustain));
    tuneSmoother.reset (effectiveValue (idx.masterTune));
    bendSmoother.reset (bendNormalised * effectiveValue (idx.bendRange));

    const float volumeDb = effectiveValue (idx.masterVolume);
    volumeSmoother.reset (volumeDb <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain (volumeDb));

    const int voiceChoice = juce::jlimit (0, 2, (int) std::lround (effectiveValue (idx.perfVoices)));
    allocator.setActiveVoiceCount (params::kVoiceCounts[(size_t) voiceChoice]);

    // Unison: start clean in the current mode (06-voices.md § Unison).
    pedalDown = false;
    unisonStack.clear();
    unisonNote = -1;
    unisonActive = effectiveBool (idx.perfUnison);
    applyUnisonVoices();

    testToneRemaining = 0;
    cpuSmoothed = 0.0f;
    scopeRing.fill (0.0f);
    scopeWrite = 0;
}

void P5XAudioProcessor::releaseResources()
{
}

bool P5XAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Mono internally, duplicated to stereo; stereo output only (00-architecture.md § Oversampling).
    if (layouts.outputBuses.size() != 1 || layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.isEmpty())
        return true;

    // Standalone input bus: mono, stereo or disabled.
    const auto in = layouts.getMainInputChannelSet();
    return inputBusEnabled && layouts.inputBuses.size() == 1
        && (in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void P5XAudioProcessor::setRouteInput (bool on)
{
    routeInput.store (on && inputBusEnabled);
    P5X_LOG (Info, Standalone, instanceId, "Route input into filter: %s", on ? "on" : "off");
}

//==================================================================================================
void P5XAudioProcessor::readBlockParameters() noexcept
{
    // 2. Read parameters once per block (with MIDI Learn overrides) and set smoother targets.
    for (int i = 0; i < params::kNumParameters; ++i)
        midiLearn.clearOverrideIfMatched (i, params[(size_t) i]->getValue());

    pwASmoother.setTarget (effectiveValue (idx.oscAPw));
    pwBSmoother.setTarget (effectiveValue (idx.oscBPw));
    fineBSmoother.setTarget (effectiveValue (idx.oscBFine));
    mixASmoother.setTarget (effectiveValue (idx.mixOscA));
    mixBSmoother.setTarget (effectiveValue (idx.mixOscB));
    mixNoiseSmoother.setTarget (effectiveValue (idx.mixNoise));
    cutoffSmoother.setTarget (effectiveValue (idx.fltCutoff));
    resSmoother.setTarget (effectiveValue (idx.fltRes));
    envAmtSmoother.setTarget (effectiveValue (idx.fltEnvAmt));
    fSustainSmoother.setTarget (effectiveValue (idx.fenvSustain));
    aSustainSmoother.setTarget (effectiveValue (idx.aenvSustain));
    tuneSmoother.setTarget (effectiveValue (idx.masterTune));
    bendSmoother.setTarget (bendNormalised * effectiveValue (idx.bendRange));
    pmFilterEnvSmoother.setTarget (effectiveValue (idx.pmFiltEnv));
    pmOscBSmoother.setTarget (effectiveValue (idx.pmOscB));
    vintageSmoother.setTarget (effectiveValue (idx.perfVintage));
    glideSeconds = effectiveValue (idx.perfGlide);

    // Unison on/off: every voice is released first, then the new mode applies (06 § Unison).
    if (const bool wantUnison = effectiveBool (idx.perfUnison); wantUnison != unisonActive)
        setUnisonMode (wantUnison);

    const int shapeChoice = juce::jlimit (0, 2, (int) std::lround (effectiveValue (idx.lfoShape)));
    wheelModSource.setParameters (effectiveValue (idx.lfoRate), (dsp::Lfo::Shape) shapeChoice, effectiveValue (idx.wmMix));

    const float volumeDb = effectiveValue (idx.masterVolume);
    volumeSmoother.setTarget (volumeDb <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain (volumeDb));

    // Stepped, toggle and choice parameters and envelope times apply without smoothing.
    auto& in = voiceInputs;
    in.oscAFreq = (int) std::lround (effectiveValue (idx.oscAFreq));
    in.oscBFreq = (int) std::lround (effectiveValue (idx.oscBFreq));
    in.shapesA = { effectiveBool (idx.oscASaw), false, effectiveBool (idx.oscAPulse) };
    in.shapesB = { effectiveBool (idx.oscBSaw), effectiveBool (idx.oscBTri), effectiveBool (idx.oscBPulse) };
    in.syncA = effectiveBool (idx.oscASync);
    in.oscBLoFreq = effectiveBool (idx.oscBLoFreq);
    in.oscBKeyboard = effectiveBool (idx.oscBKbd);
    in.pmFreqA = effectiveBool (idx.pmDestFreqA);
    in.pmPwA = effectiveBool (idx.pmDestPwA);
    in.pmFilter = effectiveBool (idx.pmDestFilter);
    in.wmFreqA = effectiveBool (idx.wmDestFreqA);
    in.wmFreqB = effectiveBool (idx.wmDestFreqB);
    in.wmPwA = effectiveBool (idx.wmDestPwA);
    in.wmPwB = effectiveBool (idx.wmDestPwB);
    in.wmFilter = effectiveBool (idx.wmDestFilter);
    in.velocityOn = effectiveBool (idx.perfVelocity);
    in.aftertouchOn = effectiveBool (idx.perfAftertouch);
    in.keyboardTrack = 0.5f * (float) juce::jlimit (0, 2, (int) std::lround (effectiveValue (idx.fltKbd)));
    in.filterEnv = { effectiveValue (idx.fenvAttack), effectiveValue (idx.fenvDecay), 0.0f, effectiveValue (idx.fenvRelease) };
    in.ampEnv = { effectiveValue (idx.aenvAttack), effectiveValue (idx.aenvDecay), 0.0f, effectiveValue (idx.aenvRelease) };
}

void P5XAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    const auto startTicks = juce::Time::getHighResolutionTicks();
    const int numSamples = buffer.getNumSamples();

    // The input (Standalone only) arrives in the same buffer; render() reads it chunk by chunk
    // before writing the output over it.
    const bool routing = routeInput.load (std::memory_order_relaxed) && getTotalNumInputChannels() > 0
                      && inputUpsampler != nullptr;

    if (downsampler == nullptr)
    {
        buffer.clear();
        return;
    }

    midiHandler.setChannel (midiChannel.load (std::memory_order_relaxed));

    if (panicRequested.exchange (false))
    {
        // Panic = All Sound Off + clear sustain + clear note stack (07-midi.md).
        allSoundOff();
        allocator.clearSustainState();
        pedalDown = false;
        heldNotes[0].store (0);
        heldNotes[1].store (0);
        sustainedNotes[0].store (0);
        sustainedNotes[1].store (0);
        P5X_LOG (Info, Engine, instanceId, "Panic");
    }

    if (testToneRequested.exchange (false))
    {
        testToneRemaining = (int) (2.0 * hostRate);
        testTonePhase = 0.0;
    }

    readBlockParameters();
    applyVoiceCountIfIdle();

    // 3. Events: on-screen/computer keyboard first (at sample 0), then the host's, sample-accurately.
    {
        const auto scope = injectFifo.read (injectFifo.getNumReady());

        for (int i = 0; i < scope.blockSize1; ++i)
        {
            const auto& m = injectBuffer[(size_t) (scope.startIndex1 + i)];
            handleMidiEvent (m.data(), messageSize (m[0]));
        }

        for (int i = 0; i < scope.blockSize2; ++i)
        {
            const auto& m = injectBuffer[(size_t) (scope.startIndex2 + i)];
            handleMidiEvent (m.data(), messageSize (m[0]));
        }
    }

    int rendered = 0;

    for (const auto metadata : midiMessages)
    {
        const int position = juce::jlimit (0, numSamples, metadata.samplePosition);

        if (position > rendered)
        {
            render (buffer, rendered, position, routing);
            rendered = position;
        }

        handleMidiEvent (metadata.data, metadata.numBytes);
    }

    render (buffer, rendered, numSamples, routing);
    midiMessages.clear();

    pushTelemetry (numSamples, juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - startTicks));
}

void P5XAudioProcessor::render (juce::AudioBuffer<float>& buffer, int start, int end, bool routing)
{
    const int numChannels = buffer.getNumChannels();
    int position = start;

    while (position < end)
    {
        const int n = juce::jmin (end - position, chunkCapacity);
        const int internalN = n * oversampling;

        // Standalone input: upsample the first input channel to the internal rate (read before
        // the output overwrites the buffer).
        voiceInputs.externalInput = nullptr;

        if (routing)
        {
            const float* inputChannel = buffer.getReadPointer (0, position);
            auto upsampled = inputUpsampler->processSamplesUp (juce::dsp::AudioBlock<const float> (&inputChannel, 1, (size_t) n));
            voiceInputs.externalInput = upsampled.getChannelPointer (0);
        }

        // Per-internal-sample parameter values.
        for (int i = 0; i < internalN; ++i)
        {
            const auto s = (size_t) i;
            const float tune = tuneSmoother.next() * 0.01f;
            smoothed[sPitchOffset][s] = bendSmoother.next() + tune;
            smoothed[sMasterTune][s] = tune;
            smoothed[sPmFilterEnv][s] = pmFilterEnvSmoother.next();
            smoothed[sPmOscB][s] = pmOscBSmoother.next();
            smoothed[sWheelAmount][s] = wheelSmoother.next();
            smoothed[sChannelPressure][s] = channelPressureSmoother.next();
            smoothed[sVintage][s] = vintageSmoother.next();
            smoothed[sPwA][s] = pwASmoother.next();
            smoothed[sPwB][s] = pwBSmoother.next();
            smoothed[sFineB][s] = fineBSmoother.next();
            smoothed[sMixA][s] = mixASmoother.next();
            smoothed[sMixB][s] = mixBSmoother.next();
            smoothed[sMixNoise][s] = mixNoiseSmoother.next();
            smoothed[sCutoff][s] = cutoffSmoother.next();
            smoothed[sResonance][s] = resSmoother.next();
            smoothed[sEnvAmount][s] = envAmtSmoother.next();
            smoothed[sFilterSustain][s] = fSustainSmoother.next();
            smoothed[sAmpSustain][s] = aSustainSmoother.next();
        }

        wheelModSource.render (smoothed[sWheelSource].data(), n);

        auto& in = voiceInputs;
        in.pitchOffset = smoothed[sPitchOffset].data();
        in.masterTune = smoothed[sMasterTune].data();
        in.pmFilterEnv = smoothed[sPmFilterEnv].data();
        in.pmOscB = smoothed[sPmOscB].data();
        in.wheelModAmount = smoothed[sWheelAmount].data();
        in.wheelModSource = smoothed[sWheelSource].data();
        in.channelPressure = smoothed[sChannelPressure].data();
        in.vintage = smoothed[sVintage].data();
        in.pwA = smoothed[sPwA].data();
        in.pwB = smoothed[sPwB].data();
        in.fineB = smoothed[sFineB].data();
        in.mixA = smoothed[sMixA].data();
        in.mixB = smoothed[sMixB].data();
        in.mixNoise = smoothed[sMixNoise].data();
        in.cutoffHz = smoothed[sCutoff].data();
        in.resonance = smoothed[sResonance].data();
        in.envAmount = smoothed[sEnvAmount].data();
        in.filterSustain = smoothed[sFilterSustain].data();
        in.ampSustain = smoothed[sAmpSustain].data();

        // Voices render straight into the oversampler's high-rate buffer; one downsampler for all.
        const float* zeroPtr = zeros.data();
        auto highRate = downsampler->processSamplesUp (juce::dsp::AudioBlock<const float> (&zeroPtr, 1, (size_t) n));
        float* mixBus = highRate.getChannelPointer (0);
        std::fill (mixBus, mixBus + internalN, 0.0f);

        for (auto& v : voices)
            v.render (mixBus, in, internalN);

        float* hostPtr = hostScratch.data();
        juce::dsp::AudioBlock<float> hostBlock (&hostPtr, 1, (size_t) n);
        downsampler->processSamplesDown (hostBlock);

        // Output stage (06-voices.md): DC blocker on the sum, master volume, then the safety clipper.
        dcBlocker.processBlock (hostScratch.data(), n);

        for (int i = 0; i < n; ++i)
            hostScratch[(size_t) i] *= volumeSmoother.next();

        if (dsp::SafetyClipper::processBlock (hostScratch.data(), n))
            P5X_LOG_RATE (Warn, 1, Engine, instanceId, "Safety clipper engaged (output above -1.9 dBFS)");

        if (testToneRemaining > 0)
        {
            const double increment = 440.0 / hostRate;
            const int toneSamples = juce::jmin (n, testToneRemaining);

            for (int i = 0; i < toneSamples; ++i)
            {
                hostScratch[(size_t) i] += kTestToneGain * (float) std::sin (juce::MathConstants<double>::twoPi * testTonePhase);
                testTonePhase += increment;
                testTonePhase -= std::floor (testTonePhase);
            }

            testToneRemaining -= toneSamples;
        }

        for (int i = 0; i < n; ++i)
        {
            scopeRing[(size_t) scopeWrite] = hostScratch[(size_t) i];
            scopeWrite = (scopeWrite + 1) % debug::kScopeSamples;
        }

        // Mono → every output channel.
        for (int ch = 0; ch < numChannels; ++ch)
            std::copy (hostScratch.begin(), hostScratch.begin() + n, buffer.getWritePointer (ch, position));

        position += n;
    }
}

void P5XAudioProcessor::pushTelemetry (int numSamples, double elapsed)
{
    // CPU: processBlock time / block duration, smoothed over 300 ms (10-debug-and-harness.md).
    if (numSamples > 0)
    {
        const double blockSeconds = numSamples / hostRate;
        const float load = (float) (100.0 * elapsed / blockSeconds);
        const float alpha = (float) (1.0 - std::exp (-blockSeconds / 0.3));
        cpuSmoothed += alpha * (load - cpuSmoothed);

        if (elapsed > blockSeconds)
            ++xruns;
    }

    debug::TelemetrySnapshot snapshot;
    snapshot.cpuPercent = cpuSmoothed;
    snapshot.sampleRate = hostRate;
    snapshot.blockSize = numSamples;
    snapshot.oversampling = oversampling;
    snapshot.xruns = xruns;
    snapshot.voiceCount = allocator.getActiveVoiceCount();

    for (int i = 0; i < debug::kScopeSamples; ++i) // oldest first
        snapshot.scope[(size_t) i] = scopeRing[(size_t) ((scopeWrite + i) % debug::kScopeSamples)];

    for (int i = 0; i < kMaxVoices; ++i)
    {
        const auto& v = voices[(size_t) i];
        auto& t = snapshot.voices[(size_t) i];

        if (v.isIdle())
        {
            t.state = debug::VoiceTelemetry::State::Idle;
            continue;
        }

        ++snapshot.activeVoices;
        t.state = allocator.isSustained (i) ? debug::VoiceTelemetry::State::Sustained
                : v.isReleasing()            ? debug::VoiceTelemetry::State::Release
                                             : debug::VoiceTelemetry::State::On;
        t.ampStage = (uint8_t) v.getAmpStage();
        t.note = (int8_t) v.getNote();
        t.velocity = v.getVelocity();
        t.oscAHz = v.getOscAHz();
        t.cutoffHz = v.getCutoffHz();
        t.ampLevel = v.getAmpLevel();
    }

    telemetry.write (snapshot);
}

void P5XAudioProcessor::handleMidiEvent (const uint8_t* data, int size)
{
    const auto result = midiHandler.handle (data, size, *this);

    midi::MonitorEvent event;
    event.timeMs = juce::Time::getMillisecondCounterHiRes();
    event.size = (uint8_t) juce::jlimit (0, 3, size);

    for (int i = 0; i < event.size; ++i)
        event.bytes[i] = data[i];

    event.dimmed = result == midi::MidiHandler::Result::WrongChannel || result == midi::MidiHandler::Result::OutOfRange;
    monitorFifo.push (event);

    if (result != midi::MidiHandler::Result::WrongChannel)
        midiActivity.fetch_add (1, std::memory_order_relaxed);

    if (result == midi::MidiHandler::Result::OutOfRange)
        P5X_LOG_RATE (Debug, 10, Midi, instanceId, "Note %d is outside 36-96, ignored", size > 1 ? (int) data[1] : -1);
}

float P5XAudioProcessor::getNormalised (int paramIndex) const noexcept
{
    const float override = midiLearn.getOverride (paramIndex);
    return std::isnan (override) ? params[(size_t) paramIndex]->getValue() : override;
}

float P5XAudioProcessor::effectiveValue (int paramIndex) noexcept
{
    return params[(size_t) paramIndex]->convertFrom0to1 (getNormalised (paramIndex));
}

void P5XAudioProcessor::applyVoiceCountIfIdle()
{
    const int choice = juce::jlimit (0, 2, (int) std::lround (effectiveValue (idx.perfVoices)));
    const int wanted = params::kVoiceCounts[(size_t) choice];

    // 06-voices.md § Voice count: a new count applies when all voices are idle.
    if (wanted != allocator.getActiveVoiceCount() && allocator.allVoicesIdle())
    {
        allocator.setActiveVoiceCount (wanted);
        applyUnisonVoices(); // the detune spread depends on the voice count
        P5X_LOG (Info, Engine, instanceId, "Voice count set to %d", wanted);
    }
}

void P5XAudioProcessor::setUnisonMode (bool on)
{
    // Switching unison on/off: every voice gets gateOff first (06-voices.md § Unison). The pedal
    // state survives the switch.
    allocator.allNotesOff();
    allocator.setSustainPedal (pedalDown);
    unisonStack.clear();
    unisonNote = -1;
    unisonActive = on;
    applyUnisonVoices();
    P5X_LOG (Info, Engine, instanceId, "Unison %s", on ? "on" : "off");
}

void P5XAudioProcessor::applyUnisonVoices() noexcept
{
    // Voice i of N: (i / (N − 1) − 0.5) × 14 cents; gain × 1.5 / √N (06-voices.md § Unison).
    const int n = allocator.getActiveVoiceCount();

    for (int i = 0; i < kMaxVoices; ++i)
    {
        if (unisonActive && i < n && n > 1)
            voices[(size_t) i].setUnison (((double) i / (double) (n - 1) - 0.5) * 14.0, 1.5f / std::sqrt ((float) n));
        else
            voices[(size_t) i].setUnison (0.0, 1.0f);
    }
}

void P5XAudioProcessor::unisonFallBack()
{
    // After a key (or the pedal) let go of the current note: return to the most recent note still
    // in the stack without retriggering, or release every voice when there's none.
    const int n = allocator.getActiveVoiceCount();
    const int top = unisonStack.top();

    if (top < 0)
    {
        for (int i = 0; i < n; ++i)
            voices[(size_t) i].release();
    }
    else if (top != unisonNote)
    {
        for (int i = 0; i < n; ++i)
            voices[(size_t) i].glideTo (top, glideSeconds);

        unisonNote = top;
    }
}

void P5XAudioProcessor::setHeld (int note, bool held) noexcept
{
    if (note < 0 || note > 127)
        return;

    const uint64_t bit = 1ull << (note & 63);
    auto& word = heldNotes[(size_t) (note >> 6)];

    if (held)
        word.fetch_or (bit, std::memory_order_relaxed);
    else
        word.fetch_and (~bit, std::memory_order_relaxed);
}

bool P5XAudioProcessor::isNoteShownDown (int note) const noexcept
{
    if (note < 0 || note > 127)
        return false;

    const auto i = (size_t) (note >> 6);
    const auto word = heldNotes[i].load (std::memory_order_relaxed) | sustainedNotes[i].load (std::memory_order_relaxed);
    return (word >> (note & 63)) & 1u;
}

bool P5XAudioProcessor::isNoteHeld (int note) const noexcept
{
    if (note < 0 || note > 127)
        return false;

    return (heldNotes[(size_t) (note >> 6)].load (std::memory_order_relaxed) >> (note & 63)) & 1u;
}

//==================================================================================================
// MidiSink (audio thread)
void P5XAudioProcessor::noteOn (int note, int velocity)
{
    const float velocity01 = (float) velocity / 127.0f;
    setHeld (note, true);

    if (note >= 0 && note < 128)
        sustainedNotes[(size_t) (note >> 6)].fetch_and (~(1ull << (note & 63)), std::memory_order_relaxed);

    if (unisonActive)
    {
        // Every active voice plays the new note, retriggered, gliding together from the previous
        // unison note (none after switching modes).
        const double from = unisonNote >= 0 ? (double) unisonNote : -1.0;
        const double glide = unisonNote >= 0 ? glideSeconds : 0.0;
        unisonStack.push (note);

        for (int i = 0; i < allocator.getActiveVoiceCount(); ++i)
            voices[(size_t) i].start (note, velocity01, glide, from);

        unisonNote = note;
        unisonVelocity = velocity01;
        return;
    }

    const auto result = allocator.noteOn (note, velocity01, glideSeconds);

    if (result.stolen)
        P5X_LOG_RATE (Warn, 10, Engine, instanceId, "Voice %d stolen: note %d -> %d", result.voice + 1,
                      result.stolenNote, note);
}

void P5XAudioProcessor::noteOff (int note)
{
    if (pedalDown && note >= 0 && note < 128 && isNoteHeld (note))
        sustainedNotes[(size_t) (note >> 6)].fetch_or (1ull << (note & 63), std::memory_order_relaxed);

    setHeld (note, false);

    if (unisonActive)
    {
        unisonStack.keyUp (note, pedalDown);
        unisonFallBack();
        return;
    }

    allocator.noteOff (note);
}

void P5XAudioProcessor::sustainPedal (bool down)
{
    pedalDown = down;
    allocator.setSustainPedal (down);

    if (! down)
    {
        sustainedNotes[0].store (0, std::memory_order_relaxed);
        sustainedNotes[1].store (0, std::memory_order_relaxed);
    }

    if (unisonActive && ! down)
    {
        unisonStack.pedalUp();
        unisonFallBack();
    }
}

void P5XAudioProcessor::allSoundOff()
{
    allocator.allSoundOff();
    unisonStack.clear();

    // Hard cut (07-midi.md): also clear the downsampler and DC blocker so their tails don't ring on.
    if (downsampler != nullptr)
        downsampler->reset();

    dcBlocker.reset();
}

void P5XAudioProcessor::allNotesOff()
{
    allocator.allNotesOff();
    unisonStack.clear();
    pedalDown = false;
    heldNotes[0].store (0);
    heldNotes[1].store (0);
    sustainedNotes[0].store (0);
    sustainedNotes[1].store (0);
}

void P5XAudioProcessor::resetAllControllers()
{
    modWheelValue = 0.0f;
    modWheelPosition.store (0.0f, std::memory_order_relaxed);
    pitchWheelPosition.store (0.0f, std::memory_order_relaxed);
    wheelSmoother.setTarget (0.0f);
    channelPressureSmoother.setTarget (0.0f);

    for (auto& v : voices)
        v.setPressure (0.0f);

    bendNormalised = 0.0f;
    bendSmoother.setTarget (0.0f);
    sustainPedal (false);
}

void P5XAudioProcessor::pitchBend (int value14)
{
    // 14-bit, centred at 8192, scaled to ± bend_range semitones (07-midi.md).
    bendNormalised = value14 >= 8192 ? (float) (value14 - 8192) / 8191.0f : (float) (value14 - 8192) / 8192.0f;
    pitchWheelPosition.store (bendNormalised, std::memory_order_relaxed);
    bendSmoother.setTarget (bendNormalised * effectiveValue (idx.bendRange));
}

void P5XAudioProcessor::modWheel (int value)
{
    modWheelValue = (float) value / 127.0f; // Wheel-Mod amount (05-modulation.md § Wheel-Mod)
    modWheelPosition.store (modWheelValue, std::memory_order_relaxed);
    wheelSmoother.setTarget (modWheelValue);
}

void P5XAudioProcessor::channelPressure (int value)
{
    // One value for all voices; used only when perf_aftertouch is on (05-modulation.md § Aftertouch).
    channelPressureSmoother.setTarget ((float) value / 127.0f);
}

void P5XAudioProcessor::polyPressure (int note, int value)
{
    const float pressure = (float) value / 127.0f;

    // Unison: every voice is playing the current note.
    if (unisonActive)
    {
        if (note == unisonNote)
            for (int i = 0; i < allocator.getActiveVoiceCount(); ++i)
                voices[(size_t) i].setPressure (pressure);

        return;
    }

    if (const int voice = allocator.findVoicePlayingNote (note); voice >= 0)
        voices[(size_t) voice].setPressure (pressure);
}

void P5XAudioProcessor::controlChange (int cc, int value)
{
    const auto result = midiLearn.handleControlChange (cc, value, *this);

    switch (result.outcome)
    {
        case midi::MidiLearn::Outcome::ReservedWhileLearning:
            P5X_LOG_RATE (Warn, 2, Learn, instanceId, "CC %d is reserved (%s)", cc, midi::MidiLearn::reservedName (cc));
            break;

        case midi::MidiLearn::Outcome::PickupCaught:
            P5X_LOG_RATE (Debug, 10, Learn, instanceId, "Pickup caught: CC %d", cc);
            break;

        default:
            break;
    }
}

void P5XAudioProcessor::programChange (int program)
{
    // Loads preset N on the message thread (07-midi.md); the audio thread never loads presets.
    if (programChangeEnabled.load (std::memory_order_relaxed))
        pendingProgram.store (program, std::memory_order_relaxed);
}

//==================================================================================================
void P5XAudioProcessor::parameterValueChanged (int parameterIndex, float newValue)
{
    if (parameterIndex >= 0 && parameterIndex < params::kNumParameters)
    {
        midiLearn.parameterChangedExternally (parameterIndex, newValue);

        // Edited flag (09 § Preset list): any change after a load, except the bend range (not in presets).
        if (presetManager != nullptr && parameterIndex != idx.bendRange)
            presetManager->markEdited();
    }
}

void P5XAudioProcessor::serviceMessageThread()
{
    midi::MidiLearn::LearnCommit commit;

    while (midiLearn.popLearnCommit (commit))
    {
        const auto name = params[(size_t) commit.paramIndex]->getName (64);

        if (commit.previousParamForCc >= 0)
            P5X_LOG (Warn, Learn, instanceId, "CC %d moved: %s -> %s", commit.cc,
                     params[(size_t) commit.previousParamForCc]->getName (64).toRawUTF8(), name.toRawUTF8());

        P5X_LOG (Info, Learn, instanceId, "%s <- CC %d", name.toRawUTF8(), commit.cc);

        if (onLearnCommitted)
            onLearnCommitted (commit);
    }

    // Host path of a learned CC (07-midi.md § Applying a learned CC): never from the audio thread.
    midi::MidiLearn::HostUpdate update;

    while (midiLearn.popHostUpdate (update))
    {
        auto* p = params[(size_t) update.paramIndex];
        p->beginChangeGesture();
        p->setValueNotifyingHost (update.value);
        p->endChangeGesture();
        midiLearn.hostUpdateApplied (update.paramIndex);
    }

    if (const int program = pendingProgram.exchange (-1, std::memory_order_relaxed); program >= 0)
    {
        presetManager->refreshUserPresets();

        if (presetManager->load (program))
            P5X_LOG (Info, State, instanceId, "Program change %d: %s", program, presetManager->getCurrentName().toRawUTF8());
        else
            P5X_LOG (Warn, State, instanceId, "Program change %d: no such preset", program);
    }

    midi::MonitorEvent event;

    while (monitorFifo.pop (event))
    {
        monitorHistory.push_back (event);
        ++monitorEventCount;

        if ((int) monitorHistory.size() > kMonitorHistory)
            monitorHistory.pop_front();
    }
}

//==================================================================================================
debug::TelemetrySnapshot P5XAudioProcessor::getTelemetry()
{
    telemetry.read (lastTelemetry);
    return lastTelemetry;
}

void P5XAudioProcessor::injectMidi (const juce::MidiMessage& message)
{
    if (message.getRawDataSize() < 1 || message.getRawDataSize() > 3)
        return;

    const auto scope = injectFifo.write (1);

    if (scope.blockSize1 == 0)
        return;

    auto& slot = injectBuffer[(size_t) scope.startIndex1];
    slot = {};
    std::copy_n (message.getRawData(), message.getRawDataSize(), slot.begin());
}

void P5XAudioProcessor::injectNoteOn (int note, int velocity)
{
    injectMidi (juce::MidiMessage::noteOn (juce::jmax (1, midiChannel.load()), note, (juce::uint8) velocity));
}

void P5XAudioProcessor::injectNoteOff (int note)
{
    injectMidi (juce::MidiMessage::noteOff (juce::jmax (1, midiChannel.load()), note));
}

void P5XAudioProcessor::setMidiChannel (int channel)
{
    midiChannel.store (juce::jlimit (0, 16, channel));
    P5X_LOG (Info, Midi, instanceId, "MIDI channel: %s", channel == 0 ? "Omni" : juce::String (channel).toRawUTF8());
}

//==================================================================================================
// State (09-presets-and-state.md)
std::unique_ptr<juce::XmlElement> P5XAudioProcessor::createSettingsElement (bool includeScale) const
{
    auto settings = std::make_unique<juce::XmlElement> ("Settings");
    settings->setAttribute ("midiChannel", midiChannel.load());
    settings->setAttribute ("takeover", midiLearn.getTakeover() == midi::Takeover::Jump ? "jump" : "pickup");
    settings->setAttribute ("hq", hqMode.load() ? 1 : 0);
    settings->setAttribute ("programChange", programChangeEnabled.load() ? 1 : 0);

    if (includeScale)
        settings->setAttribute ("scale", (double) windowScale.load());

    return settings;
}

void P5XAudioProcessor::readSettingsElement (const juce::XmlElement& settings, bool includeScale)
{
    if (settings.hasAttribute ("midiChannel"))
        midiChannel.store (juce::jlimit (0, 16, settings.getIntAttribute ("midiChannel")));

    if (settings.hasAttribute ("takeover"))
        midiLearn.setTakeover (settings.getStringAttribute ("takeover").equalsIgnoreCase ("jump")
                                   ? midi::Takeover::Jump
                                   : midi::Takeover::Pickup);

    hqMode.store (settings.getBoolAttribute ("hq", hqMode.load()));
    programChangeEnabled.store (settings.getBoolAttribute ("programChange", programChangeEnabled.load()));

    if (includeScale && settings.hasAttribute ("scale"))
    {
        windowScale.store (clampWindowScale (settings.getDoubleAttribute ("scale", 0.7)));
    }
}

void P5XAudioProcessor::loadGlobalDefaults()
{
    if (auto settings = juce::parseXML (paths::settingsFile()); settings != nullptr && settings->hasTagName ("Settings"))
        readSettingsElement (*settings, false);

    // The default map applies to new instances; a host state with <MidiMap> replaces it (07-midi.md).
    if (auto map = juce::parseXML (paths::midiMapFile()); map != nullptr && map->hasTagName ("MidiMap"))
        midiLearn.loadXml (*map);
}

void P5XAudioProcessor::saveSettingsAsDefault()
{
    paths::appDataDir().createDirectory();

    if (createSettingsElement (false)->writeTo (paths::settingsFile()))
        P5X_LOG (Debug, State, instanceId, "Settings saved as defaults");
    else
        P5X_LOG (Error, State, instanceId, "Couldn't write settings.xml");
}

bool P5XAudioProcessor::saveMidiMapAsDefault()
{
    paths::appDataDir().createDirectory();
    const bool ok = midiLearn.createXml()->writeTo (paths::midiMapFile());

    if (ok)
        P5X_LOG (Info, Learn, instanceId, "MIDI map saved as default (%d mappings)", midiLearn.getNumMappings());
    else
        P5X_LOG (Error, Learn, instanceId, "Couldn't write midi-map.xml");

    return ok;
}

void P5XAudioProcessor::clearMidiMap()
{
    midiLearn.clearAll();
    P5X_LOG (Info, Learn, instanceId, "All MIDI mappings cleared");
}

void P5XAudioProcessor::resetToDefaults()
{
    {
        presets::PresetManager::ScopedApply applying (*presetManager);

        for (auto* p : params)
            p->setValueNotifyingHost (p->getDefaultValue());
    }

    presetManager->resetToInit();
    midiLearn.armAllPickups();
}

void P5XAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement root ("P5XState");
    root.setAttribute ("version", kStateVersion);

    if (auto parameters = apvts.copyState().createXml())
        root.addChildElement (parameters.release());

    auto* preset = root.createNewChildElement ("Preset");
    preset->setAttribute ("name", presetManager->getCurrentName());
    preset->setAttribute ("index", presetManager->getCurrentIndex());
    preset->setAttribute ("edited", presetManager->isEdited() ? 1 : 0);

    root.addChildElement (midiLearn.createXml().release());
    root.addChildElement (createSettingsElement (true).release());
    root.createNewChildElement ("Seed")->setAttribute ("value", juce::String ((juce::uint64) seed.load()));

    copyXmlToBinary (root, destData);
}

void P5XAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Tolerant: unknown content ignored, missing values take defaults, invalid values clamped;
    // never crash on bad data (09-presets-and-state.md § Plugin state format).
    const auto xml = (data != nullptr && sizeInBytes > 0) ? getXmlFromBinary (data, sizeInBytes) : nullptr;

    if (xml == nullptr || ! xml->hasTagName ("P5XState"))
    {
        P5X_LOG (Warn, State, instanceId, "State unreadable; loading defaults");
        resetToDefaults();
        return;
    }

    const auto versionText = xml->getStringAttribute ("version").trim();
    const int version = (versionText.isNotEmpty() && versionText.containsOnly ("0123456789")) ? versionText.getIntValue() : 0;

    if (version < 1)
    {
        P5X_LOG (Warn, State, instanceId, "State has a missing or invalid version; loading defaults");
        resetToDefaults();
        return;
    }

    if (version > kStateVersion)
        P5X_LOG (Warn, State, instanceId, "State version %d is newer than this build (%d); loading what it can",
                 version, kStateVersion);

    const auto* parameters = xml->getChildByName (apvts.state.getType());
    presets::PresetManager::ScopedApply applying (*presetManager); // restoring isn't an edit

    for (size_t i = 0; i < params.size(); ++i)
    {
        auto* p = params[i];
        float normalised = p->getDefaultValue();

        if (parameters != nullptr)
        {
            for (const auto* child : parameters->getChildIterator())
            {
                if (child->getStringAttribute ("id") != params::kAllIds[i])
                    continue;

                if (const auto text = child->getStringAttribute ("value"); isNumber (text))
                {
                    const auto& range = p->getNormalisableRange();
                    const float real = juce::jlimit (range.start, range.end, (float) text.getDoubleValue());
                    normalised = p->convertTo0to1 (real);
                }

                break;
            }
        }

        p->setValueNotifyingHost (normalised);
    }

    if (const auto* preset = xml->getChildByName ("Preset"))
        presetManager->restore (preset->getStringAttribute ("name", "Init").substring (0, 64),
                                preset->getIntAttribute ("index", 0), preset->getBoolAttribute ("edited", false));
    else
        presetManager->resetToInit();

    if (const auto* map = xml->getChildByName ("MidiMap"))
        midiLearn.loadXml (*map);

    if (const auto* settings = xml->getChildByName ("Settings"))
        readSettingsElement (*settings, true);

    if (const auto* seedElement = xml->getChildByName ("Seed"))
    {
        const auto text = seedElement->getStringAttribute ("value").trim();

        if (text.isNotEmpty() && text.length() <= 20 && text.containsOnly ("0123456789"))
            seed.store (std::strtoull (text.toRawUTF8(), nullptr, 10));
    }

    midiLearn.armAllPickups();
    P5X_LOG (Info, State, instanceId, "State loaded (%d MIDI mappings)", midiLearn.getNumMappings());
}

//==================================================================================================
// Dump state (10-debug-and-harness.md § Debug console window)
juce::String P5XAudioProcessor::createStateDump()
{
    juce::String text;
    const auto nl = "\r\n";

    text << "P5X state dump " << juce::Time::getCurrentTime().toISO8601 (true) << nl;
    text << "Build: version " << JucePlugin_VersionString << ", git " << P5X_GIT_HASH
#if JUCE_DEBUG
         << ", Debug"
#else
         << ", Release"
#endif
         << ", instance " << (int) instanceId << nl << nl;

    text << "[Preset]" << nl << "name=" << presetManager->getCurrentName() << nl
         << "index=" << presetManager->getCurrentIndex() << nl << "edited=" << (presetManager->isEdited() ? 1 : 0) << nl << nl;

    text << "[Parameters]" << nl;

    for (auto* p : params)
        text << p->getParameterID() << "=" << juce::String ((double) p->convertFrom0to1 (p->getValue()), 7)
             << "    ; " << p->getCurrentValueAsText() << " " << p->getLabel() << nl;

    text << nl << "[MidiMap]" << nl;

    for (int cc = 0; cc < midi::MidiLearn::kNumCcs; ++cc)
        if (const int p = midiLearn.getParamForCc (cc); p >= 0)
            text << "cc" << cc << "=" << params[(size_t) p]->getParameterID() << nl;

    text << nl << "[Settings]" << nl << "midiChannel=" << midiChannel.load() << nl
         << "takeover=" << (midiLearn.getTakeover() == midi::Takeover::Jump ? "jump" : "pickup") << nl
         << "hq=" << (hqMode.load() ? 1 : 0) << nl << "programChange=" << (programChangeEnabled.load() ? 1 : 0) << nl
         << "scale=" << (double) windowScale.load() << nl << "seed=" << juce::String ((juce::uint64) seed.load()) << nl << nl;

    text << "[Voices]" << nl;
    const auto t = getTelemetry();
    static const char* states[] = { "idle", "on", "release", "sustained" };

    for (int i = 0; i < kMaxVoices; ++i)
    {
        const auto& v = t.voices[(size_t) i];
        text << "voice" << (i + 1) << "=" << states[(int) v.state] << " note " << (int) v.note
             << " vel " << juce::String (v.velocity, 2) << " oscA " << juce::String (v.oscAHz, 1) << " Hz"
             << " cutoff " << juce::String (v.cutoffHz, 0) << " Hz amp " << juce::String (v.ampLevel, 3) << nl;
    }

    return text;
}

juce::File P5XAudioProcessor::dumpState()
{
    const auto dir = paths::appDataDir().getChildFile ("dumps");
    const auto file = dir.getChildFile ("p5x-dump-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".txt");

    if (dir.createDirectory() && file.replaceWithText (createStateDump()))
    {
        P5X_LOG (Info, State, instanceId, "State dumped to %s", file.getFullPathName().toRawUTF8());
        return file;
    }

    P5X_LOG (Error, State, instanceId, "Couldn't write the state dump");
    return {};
}

//==================================================================================================
juce::AudioProcessorEditor* P5XAudioProcessor::createEditor()
{
    return new P5XAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new P5XAudioProcessor();
}
