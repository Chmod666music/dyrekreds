// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Andrea De Murtas
//
// Headless synth tests: note lifecycle, oscillator pitch, Scala microtuning,
// mono note priority, arpeggiator and delay tempo sync, MIDI-learn and state
// round-trips, factory presets and numerical safety under extreme settings.
// Exits non-zero on failure; run by CI on every platform.

#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <utility>
#include <vector>
#include "../src/PluginProcessor.h"
#include "../src/Presets.h"
#include "../src/SampleWaveform.h"

namespace
{

int failures = 0;

void check(bool condition, const juce::String& what)
{
    std::cout << (condition ? "  ok: " : "FAIL: ") << what << std::endl;
    if (! condition)
        ++failures;
}

void setParam(GaldrAudioProcessor& p, const char* id, float value)
{
    auto* rp = p.apvts.getParameter(id);
    jassert(rp != nullptr);
    rp->setValueNotifyingHost(rp->convertTo0to1(value));
}

// Every effect after the voices turned off, so the output is the raw voice
// mix through the (transparent at these levels) tanh output stage.
void neutralise(GaldrAudioProcessor& p)
{
    setParam(p, pid::distMix, 0.0f);
    setParam(p, pid::crushMix, 0.0f);
    setParam(p, pid::rmMix, 0.0f);
    setParam(p, pid::chorusMix, 0.0f);
    setParam(p, pid::tremDepth, 0.0f);
    setParam(p, pid::delayMix, 0.0f);
    setParam(p, pid::revMix, 0.0f);
    setParam(p, pid::bzLvl, 0.0f);
    setParam(p, pid::lfo1Depth, 0.0f);
    setParam(p, pid::lfo2Depth, 0.0f);
    setParam(p, pid::driftAmt, 0.0f);
}

struct Event
{
    int sample;
    juce::MidiMessage msg;
};

// Renders the synth with the given MIDI events (sample positions relative to
// the start of the render) and returns the first output channel.
std::vector<float> render(GaldrAudioProcessor& p, double sr, int blockSize, double seconds,
                          const std::vector<Event>& events)
{
    const int total = ((int) std::ceil(seconds * sr / blockSize)) * blockSize;
    std::vector<float> out;
    out.reserve((size_t) total);

    juce::AudioBuffer<float> buffer(juce::jmax(1, p.getTotalNumOutputChannels()), blockSize);

    for (int pos = 0; pos < total; pos += blockSize)
    {
        juce::MidiBuffer midi;
        for (const auto& e : events)
            if (e.sample >= pos && e.sample < pos + blockSize)
                midi.addEvent(e.msg, e.sample - pos);
        p.processBlock(buffer, midi);
        for (int i = 0; i < blockSize; ++i)
            out.push_back(buffer.getSample(0, i));
    }
    return out;
}
    struct StereoRender
{
    std::vector<float> left;
    std::vector<float> right;
};

    StereoRender renderStereo(
    GaldrAudioProcessor& p,
    double sr,
    int blockSize,
    double seconds,
    const std::vector<Event>& events)
{
    const int total =
        ((int) std::ceil(seconds * sr / blockSize)) * blockSize;

    StereoRender out;
    out.left.reserve((size_t) total);
    out.right.reserve((size_t) total);

    juce::AudioBuffer<float> buffer(
        juce::jmax(2, p.getTotalNumOutputChannels()),
        blockSize);

    for (int pos = 0; pos < total; pos += blockSize)
    {
        juce::MidiBuffer midi;

        for (const auto& event : events)
            if (event.sample >= pos
                && event.sample < pos + blockSize)
            {
                midi.addEvent(event.msg, event.sample - pos);
            }

        p.processBlock(buffer, midi);

        for (int i = 0; i < blockSize; ++i)
        {
            out.left.push_back(buffer.getSample(0, i));
            out.right.push_back(buffer.getSample(1, i));
        }
    }

    return out;
}

float peakIn(const std::vector<float>& v, double sr, double t0, double t1)
{
    const int a = juce::jlimit(0, (int) v.size(), (int) (t0 * sr));
    const int b = juce::jlimit(0, (int) v.size(), (int) (t1 * sr));
    float m = 0.0f;
    for (int i = a; i < b; ++i)
        m = juce::jmax(m, std::abs(v[(size_t) i]));
    return m;
}

// Fundamental estimate from interpolated positive-going zero crossings; good
// to a small fraction of a cycle on the sine-wave patches the tests use.
float measureFreq(const std::vector<float>& v, double sr, double t0, double t1)
{
    const int a = juce::jlimit(1, (int) v.size(), (int) (t0 * sr));
    const int b = juce::jlimit(1, (int) v.size(), (int) (t1 * sr));
    double first = -1.0, last = -1.0;
    int count = 0;
    for (int i = a; i < b; ++i)
        if (v[(size_t) (i - 1)] <= 0.0f && v[(size_t) i] > 0.0f)
        {
            const double frac = v[(size_t) (i - 1)]
                                / ((double) v[(size_t) (i - 1)] - v[(size_t) i]);
            const double t = ((double) (i - 1) + frac) / sr;
            if (first < 0.0)
                first = t;
            last = t;
            ++count;
        }
    return count > 1 ? (float) ((count - 1) / (last - first)) : 0.0f;
}

// Windowed spectral estimate for overlap-add/time-stretched material, where
// grain boundaries can introduce extra zero crossings and correlation sidebands.
float measurePeriodicFreq(const std::vector<float>& v, double sr, double t0, double t1,
                          float minimumHz, float maximumHz)
{
    const int a = juce::jlimit(0, (int) v.size(), (int) (t0 * sr));
    const int b = juce::jlimit(0, (int) v.size(), (int) (t1 * sr));
    double bestMagnitude = -1.0;
    float bestFrequency = minimumHz;

    for (float frequency = minimumHz; frequency <= maximumHz; frequency += 0.25f)
    {
        double real = 0.0, imaginary = 0.0;
        for (int i = a; i < b; ++i)
        {
            const double phase = juce::MathConstants<double>::twoPi
                               * frequency * (double) (i - a) / sr;
            const double window = 0.5 - 0.5 * std::cos(
                juce::MathConstants<double>::twoPi * (double) (i - a)
                / (double) juce::jmax(1, b - a - 1));
            real += v[(size_t) i] * window * std::cos(phase);
            imaginary -= v[(size_t) i] * window * std::sin(phase);
        }
        const double magnitude = real * real + imaginary * imaginary;
        if (magnitude > bestMagnitude)
        {
            bestMagnitude = magnitude;
            bestFrequency = frequency;
        }
    }

    return bestFrequency;
}

bool allFinite(const std::vector<float>& v, float& worst)
{
    worst = 0.0f;
    bool ok = true;
    for (float x : v)
    {
        if (! std::isfinite(x))
            return false;
        worst = juce::jmax(worst, std::abs(x));
        // the tanh output stage bounds every sample below unity
        ok = ok && worst <= 1.01f;
    }
    return ok;
}
void testLongSampleWaveform()
{
    // 8192 * 1,000,000 overflows a 32-bit int in the old waveform code.
    dyrekreds::SampleData sample;
    sample.audio.setSize(2, 1000000);
    sample.audio.clear();
    sample.audio.setSample(0, 750000, 0.75f);
    sample.audio.setSample(1, 900000, -0.5f);

    const auto peaks = dyrekreds::buildSampleWaveform(sample);
    check(peaks.size() == 8192, "long sample waveform has 8192 points");
    if (peaks.size() == 8192)
    {
        check(std::abs(peaks[6144] - 0.75f) < 1.0e-6f,
              "waveform shows impulse at the correct position");
        check(std::abs(peaks[7372] - 0.5f) < 1.0e-6f,
              "waveform includes the second channel");
        check(std::count_if(peaks.begin(), peaks.end(),
                            [](float peak) { return peak > 0.0f; }) == 2,
              "waveform has no false spikes from integer overflow");
    }
}

void testSampleLoading()
{
    std::cout << "sample loading" << std::endl;

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    check(formats.findFormatForFileExtension("mp3") != nullptr,
          "MP3 decoder is registered");
    check(dyrekreds::SampleLoader::isSupportedFile(juce::File("sample.mp3")),
          "MP3 files are accepted by the sample loader");

    const auto mp3Fixture = juce::File(__FILE__)
                                .getParentDirectory()
                                .getParentDirectory()
                                .getChildFile("JUCE/examples/Assets/Notifications/sounds/served.mp3");
    check(mp3Fixture.existsAsFile(), "MP3 test fixture exists");

    const auto mp3 = dyrekreds::SampleLoader::load(mp3Fixture);
    check((bool) mp3, "MP3 sample loads"
                         + (mp3.error.isNotEmpty() ? ": " + mp3.error
                                                   : juce::String()));
    if (mp3)
    {
        check(mp3.sample->isValid(), "loaded MP3 sample is valid");
        check(mp3.sample->audio.getNumSamples() > 0,
              "loaded MP3 contains decoded audio");
    }

    juce::MemoryBlock invalidMp3("not an mp3", 10);
    check(! dyrekreds::SampleLoader::load(invalidMp3, "broken.mp3"),
          "invalid MP3 is rejected without replacing the sample");

    constexpr double sampleRate = 48000.0;
    constexpr int numSamples = 4800;

    auto file = juce::File::getSpecialLocation(juce::File::tempDirectory)
                    .getNonexistentChildFile(
                        "dyrekreds-sample-loader", ".wav", false);

    juce::AudioBuffer<float> source(1, numSamples);

    for (int i = 0; i < numSamples; ++i)
    {
        const auto phase =
            juce::MathConstants<double>::twoPi
            * 220.0
            * (double) i
            / sampleRate;

        source.setSample(0, i, 0.5f * (float) std::sin(phase));
    }

    juce::WavAudioFormat wavFormat;

    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(
            new juce::FileOutputStream(file),
            sampleRate,
            1,
            16,
            {},
            0));

    check(writer != nullptr, "temporary WAV writer opens");

    if (writer == nullptr)
    {
        file.deleteFile();
        return;
    }

    check(writer->writeFromAudioSampleBuffer(
              source, 0, numSamples),
          "temporary WAV is written");

    writer.reset();

    GaldrAudioProcessor processor;

    const auto loaded = processor.loadSample(file);

    check((bool) loaded, "WAV sample loads");

    if (loaded)
    {
        check(loaded.sample->isValid(),
              "loaded sample is valid");

        check(loaded.sample->audio.getNumChannels() == 1,
              "mono channel count survives");

        check(loaded.sample->audio.getNumSamples() == numSamples,
              "sample length survives");

        check(std::abs(loaded.sample->sampleRate - sampleRate) < 0.01,
              "sample rate survives");

        check(processor.getSampleName()
                  == file.getFileNameWithoutExtension(),
              "sample name is exposed");

        check(loaded.sample->normalisationGain > 1.7f
                  && loaded.sample->normalisationGain < 1.9f,
              "quiet sample is normalised close to -1 dBFS");

        check(loaded.sample->detectedMidiNote == 57,
              "A3 sample pitch is detected");

        check(std::abs(loaded.sample->detectedCents) < 2.0f,
              "detected A3 pitch is close to concert tuning");

        check((int) processor.apvts.getRawParameterValue(pid::sampleRoot)->load() == 57,
              "detected pitch updates the sample Root parameter");
    }

    // Keep the original playback assertions explicit: C4 as root transposes
    // the A3 fixture only when requested manually.
    setParam(processor, pid::sampleRoot, 60.0f);
    neutralise(processor);
    setParam(processor, pid::osc1Lvl, 0.0f);
    setParam(processor, pid::osc2Lvl, 0.0f);
    setParam(processor, pid::subLvl, 0.0f);
    setParam(processor, pid::noiseLvl, 0.0f);
    setParam(processor, pid::attack, 0.001f);
    setParam(processor, pid::decay, 0.001f);
    setParam(processor, pid::sustain, 1.0f);
    setParam(processor, pid::release, 0.01f);
    setParam(processor, pid::filterDrive, 0.0f);
    setParam(processor, pid::gain, 1.0f);

    processor.prepareToPlay(sampleRate, 128);

    const std::vector<Event> sampleEvents {
        { 0,          juce::MidiMessage::noteOn(1, 60, 1.0f) },
        { numSamples, juce::MidiMessage::noteOff(1, 60) }
    };

    const auto sampleRender =
        render(processor, sampleRate, 128, 0.12, sampleEvents);

    check(peakIn(sampleRender, sampleRate, 0.005, 0.09) > 0.01f,
          "loaded sample renders from MIDI with oscillators muted");

    setParam(processor, pid::sampleEnd, 0.25f);
    const auto trimmedSampleRender =
        render(processor, sampleRate, 128, 0.12, sampleEvents);
    check(peakIn(trimmedSampleRender, sampleRate, 0.005, 0.02) > 0.01f,
          "sample end keeps audio inside the selected range");
    check(peakIn(trimmedSampleRender, sampleRate, 0.04, 0.08) < 0.0001f,
          "sample end stops audio outside the selected range");
    setParam(processor, pid::sampleEnd, 1.0f);

    const float rootC4Frequency =
        measureFreq(sampleRender, sampleRate, 0.005, 0.09);

    check(std::abs(rootC4Frequency / 220.0f - 1.0f) < 0.01f,
          "root C4 preserves the sample pitch");

    const std::vector<Event> heldSampleEvents {
        { 0, juce::MidiMessage::noteOn(1, 60, 1.0f) },
        { (int) (sampleRate * 0.28), juce::MidiMessage::noteOff(1, 60) }
    };

    setParam(processor, pid::sampleSpeed, 0.5f);
    const auto halfSpeedRender =
        render(processor, sampleRate, 128, 0.25, heldSampleEvents);
    check(peakIn(halfSpeedRender, sampleRate, 0.12, 0.17) > 0.005f,
          "half-speed time stretch extends sample duration");
    const float halfSpeedFrequency = measurePeriodicFreq(
        halfSpeedRender, sampleRate, 0.04, 0.14, 180.0f, 260.0f);
    check(std::abs(halfSpeedFrequency / 220.0f - 1.0f) < 0.03f,
          "Speed changes duration without changing pitch (got "
              + juce::String(halfSpeedFrequency, 2) + " Hz)");

    setParam(processor, pid::samplePitch, 12.0f);
    const auto pitchedRender =
        render(processor, sampleRate, 128, 0.25, heldSampleEvents);
    const float pitchedFrequency = measurePeriodicFreq(
        pitchedRender, sampleRate, 0.04, 0.14, 360.0f, 520.0f);
    check(std::abs(pitchedFrequency / 440.0f - 1.0f) < 0.04f,
          "Pitch transposes without cancelling half-speed stretch (got "
              + juce::String(pitchedFrequency, 2) + " Hz)");

    setParam(processor, pid::sampleSpeed, 1.0f);
    setParam(processor, pid::samplePitch, 0.0f);

    for (const double stretchRate : { 44100.0, 96000.0 })
    {
        GaldrAudioProcessor stretchProcessor;
        check((bool) stretchProcessor.loadSample(file),
              "time-stretch fixture loads at " + juce::String((int) stretchRate) + " Hz");
        neutralise(stretchProcessor);
        setParam(stretchProcessor, pid::osc1Lvl, 0.0f);
        setParam(stretchProcessor, pid::osc2Lvl, 0.0f);
        setParam(stretchProcessor, pid::subLvl, 0.0f);
        setParam(stretchProcessor, pid::noiseLvl, 0.0f);
        setParam(stretchProcessor, pid::sampleSpeed, 0.5f);
        setParam(stretchProcessor, pid::stretchMode, 2.0f);
        setParam(stretchProcessor, pid::attack, 0.001f);
        setParam(stretchProcessor, pid::decay, 0.001f);
        setParam(stretchProcessor, pid::sustain, 1.0f);
        setParam(stretchProcessor, pid::release, 0.01f);
        stretchProcessor.prepareToPlay(stretchRate, 128);

        const std::vector<Event> stretchEvents {
            { 0, juce::MidiMessage::noteOn(1, 57, 1.0f) },
            { (int) (stretchRate * 0.18), juce::MidiMessage::noteOff(1, 57) }
        };
        const auto stretched = render(
            stretchProcessor, stretchRate, 128, 0.2, stretchEvents);
        float stretchWorst = 0.0f;
        check(allFinite(stretched, stretchWorst)
                  && peakIn(stretched, stretchRate, 0.04, 0.14) > 0.001f,
              "percussive time stretch stays live and bounded at "
                  + juce::String((int) stretchRate) + " Hz");
    }

    setParam(processor, pid::sampleRoot, 72.0f);

    const auto rootC5Render =
        render(processor, sampleRate, 128, 0.12, sampleEvents);

    const float rootC5Frequency = measurePeriodicFreq(
        rootC5Render, sampleRate, 0.02, 0.09, 90.0f, 140.0f);

    check(std::abs(rootC5Frequency / 110.0f - 1.0f) < 0.03f,
          "root C5 transposes the sample down one octave (got "
              + juce::String(rootC5Frequency, 2) + " Hz)");
    setParam(processor, pid::sampleMode, 1.0f);
    setParam(processor, pid::sampleRoot, 60.0f);
    setParam(processor, pid::grainSize, 0.04f);
    setParam(processor, pid::grainDensity, 20.0f);
    setParam(processor, pid::grainPosition, 0.0f);
    setParam(processor, pid::grainSpread, 0.0f);

    setParam(processor, pid::sampleStart, 0.25f);
    setParam(processor, pid::sampleEnd, 0.75f);
    setParam(processor, pid::grainPosition, 0.5f);
    check(std::abs(processor.getGranularDisplayPosition() - 0.5f) < 0.001f,
          "idle granular display maps position into the selected sample range");
    setParam(processor, pid::sampleStart, 0.0f);
    setParam(processor, pid::sampleEnd, 1.0f);
    setParam(processor, pid::grainPosition, 0.0f);

    const auto granularRender =
        render(processor, sampleRate, 128, 0.12, sampleEvents);

    check(peakIn(granularRender, sampleRate, 0.005, 0.09) > 0.001f,
        "granular mode renders audible grains");

    float granularWorst = 0.0f;
    const bool granularFinite =
    allFinite(granularRender, granularWorst);

    check(granularFinite,
      "granular output stays finite and bounded"
          " (worst "
          + juce::String(granularWorst, 4)
          + ")");
    const juce::StringArray motionNames {
    "Forward",
    "Random",
    "Drift",
    "Reverse",
    "Bounce"
};

    setParam(processor, pid::sampleStart, 0.25f);
    setParam(processor, pid::sampleEnd, 0.75f);

    for (int motion = 0; motion < motionNames.size(); ++motion)
{
    setParam(
        processor,
        pid::grainMotion,
        (float) motion);

    setParam(processor, pid::grainPosition, 0.5f);
    setParam(processor, pid::grainDensity, 24.0f);
    setParam(processor, pid::grainSpread, 0.15f);

    const auto motionRender =
        render(
            processor,
            sampleRate,
            128,
            0.12,
            sampleEvents);

    float motionWorst = 0.0f;
    const bool motionFinite =
        allFinite(motionRender, motionWorst);

    const auto motionName =
        motionNames[motion];

    check(
        peakIn(
            motionRender,
            sampleRate,
            0.005,
            0.09) > 0.001f,
        motionName
            + " motion renders audible grains");

    check(
        motionFinite,
        motionName
            + " motion stays finite and bounded"
            + " (worst "
            + juce::String(motionWorst, 4)
            + ")");

    const float playhead =
        processor.getGranularPlayhead();

    check(
        playhead >= 0.25f
            && playhead <= 0.75f,
        motionName
            + " playhead stays inside the sample"
            + " (position "
            + juce::String(playhead, 4)
            + ")");
}

setParam(processor, pid::sampleStart, 0.0f);
setParam(processor, pid::sampleEnd, 1.0f);

setParam(processor, pid::grainMotion, 0.0f);
    setParam(processor, pid::grainDensity, 80.0f);
    setParam(processor, pid::grainStereo, 1.0f);

    const auto stereoGranularRender =
    renderStereo(
        processor,
        sampleRate,
        128,
        0.12,
        sampleEvents);

    float stereoDifference = 0.0f;

    const int stereoStart =
    juce::jlimit(
        0,
        (int) stereoGranularRender.left.size(),
        (int) (0.005 * sampleRate));

    const int stereoEnd =
    juce::jlimit(
        0,
        (int) stereoGranularRender.left.size(),
        (int) (0.09 * sampleRate));

    for (int i = stereoStart; i < stereoEnd; ++i)
{
    stereoDifference =
        juce::jmax(
            stereoDifference,
            std::abs(
                stereoGranularRender.left[(size_t) i]
                - stereoGranularRender.right[(size_t) i]));
}

    check(
    stereoDifference > 0.001f,
    "granular stereo spread separates left and right"
        " (difference "
        + juce::String(stereoDifference, 4)
        + ")");
    setParam(processor, pid::sampleMode, 2.0f);
    setParam(processor, pid::grainPosition, 0.5f);
    setParam(processor, pid::grainSpread, 0.0f);
    setParam(processor, pid::grainStereo, 0.0f);
    setParam(processor, pid::grainDensity, 20.0f);

    const auto freezeRender =
    render(
        processor,
        sampleRate,
        128,
        0.12,
        sampleEvents);

    check(
    peakIn(freezeRender, sampleRate, 0.005, 0.09) > 0.001f,
    "freeze mode renders audible grains");

    float freezeWorst = 0.0f;
    const bool freezeFinite =
    allFinite(freezeRender, freezeWorst);

    check(
    freezeFinite,
    "freeze output stays finite and bounded"
        " (worst "
        + juce::String(freezeWorst, 4)
        + ")");

    setParam(processor, pid::sampleLvl, 0.0f);

    const auto mutedSampleRender =
        render(processor, sampleRate, 128, 0.12, sampleEvents);

    check(peakIn(mutedSampleRender, sampleRate, 0.005, 0.09) < 1.0e-5f,
          "sample level can mute the sample source");

    const auto sampleBeforeFailure = processor.currentSample();

    const auto failed = processor.loadSample(
        file.getSiblingFile("missing-dyrekreds-sample.wav"));

    check(! failed, "missing sample is rejected");

    check(processor.currentSample() == sampleBeforeFailure,
          "failed load keeps the current sample");

    const auto presetState =
        processor.capturePresetState();

    const auto embeddedData =
        presetState.getProperty("sampleData");

    check(
        (bool) presetState.getProperty("hasSampleState", false)
            && embeddedData.isBinaryData()
            && embeddedData.getBinaryData() != nullptr
            && ! embeddedData.getBinaryData()->isEmpty(),
        "preset embeds the imported sample");

    const auto presetXml =
        presetState.createXml();

    check(
        presetXml != nullptr,
        "embedded sample preset serialises to XML");

    const auto presetRoundTrip =
        presetXml != nullptr
            ? juce::ValueTree::fromXml(*presetXml)
            : juce::ValueTree();

    juce::MemoryBlock sessionState;
    processor.getStateInformation(sessionState);

    check(
        file.deleteFile(),
        "original WAV is removed before restore");

    GaldrAudioProcessor presetProcessor;
    presetProcessor.applyStateTree(presetRoundTrip);

    const auto presetSample =
        presetProcessor.currentSample();

    check(
        presetSample != nullptr
            && presetSample->isValid(),
        "preset restores the embedded sample without the original file");

    if (presetSample != nullptr)
    {
        check(
            presetSample->name
                == file.getFileNameWithoutExtension(),
            "preset restores the embedded sample name");

        check(
            presetSample->audio.getNumSamples()
                == numSamples,
            "preset restores the embedded sample audio");
    }

    GaldrAudioProcessor restoredProcessor;

    restoredProcessor.setStateInformation(
        sessionState.getData(),
        (int) sessionState.getSize());

    const auto restoredSample =
        restoredProcessor.currentSample();

    check(
        restoredSample != nullptr
            && restoredSample->isValid(),
        "host state restores the embedded sample");

    if (restoredSample != nullptr)
    {
        check(
            restoredSample->audio.getNumSamples()
                == numSamples,
            "host state restores embedded sample audio");
    }

    processor.clearSample();

    check(
        processor.currentSample() == nullptr,
        "sample can be cleared");

    check(
        ! file.existsAsFile(),
        "temporary WAV remains removed");
}
void testStateRoundTrip()
{
    std::cout << "state round-trip" << std::endl;
    GaldrAudioProcessor a;
    juce::Random rng(0x5EED);
    for (auto* param : a.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*>(param))
        {
            // snap through the parameter's own range so stepped parameters
            // (bools, choices) hold a legal value, as any host set would
            const float denorm = rp->convertFrom0to1(rng.nextFloat());
            rp->setValueNotifyingHost(rp->convertTo0to1(denorm));
        }

    juce::MemoryBlock state;
    a.getStateInformation(state);

    GaldrAudioProcessor b;
    b.setStateInformation(state.getData(), (int) state.getSize());

    bool same = true;
    for (int i = 0; i < a.getParameters().size(); ++i)
    {
        auto* pa = dynamic_cast<juce::RangedAudioParameter*>(a.getParameters()[i]);
        auto* pb = dynamic_cast<juce::RangedAudioParameter*>(b.getParameters()[i]);
        if (pa != nullptr && pb != nullptr
            && std::abs(pa->getValue() - pb->getValue()) > 1.0e-5f)
        {
            same = false;
            std::cout << "  mismatch: " << pa->paramID << std::endl;
        }
    }
    check(same, "all parameter values survive save/load");

    a.setLastEditorSize(1464, 1212);
    auto fullState = a.captureFullState();
    GaldrAudioProcessor editorStateRoundTrip;
    editorStateRoundTrip.applyStateTree(fullState);
    check(editorStateRoundTrip.getLastEditorSize() == juce::Point<int>(1464, 1212),
          "editor size survives a host session round-trip");

    const auto presetState = a.capturePresetState();
    check(! presetState.hasProperty("editorWidth")
              && ! presetState.hasProperty("editorHeight"),
          "editor size is not stored in sound presets");

    std::unique_ptr<juce::AudioProcessorEditor> firstEditor(a.createEditor());
    firstEditor->setSize(1098, 909);
    const auto resizedWidth = firstEditor->getWidth();
    const auto resizedHeight = firstEditor->getHeight();
    firstEditor.reset();
    std::unique_ptr<juce::AudioProcessorEditor> reopenedEditor(a.createEditor());
    check(reopenedEditor->getWidth() == resizedWidth
              && reopenedEditor->getHeight() == resizedHeight,
          "editor size survives closing and reopening the editor");

    auto tree = b.capturePresetState();
    tree.removeProperty("stateVersion", nullptr);
    b.applyStateTree(tree);
    check(true, "version-0 state applies without crashing");
}

void testEditorRestoreOrder()
{
    std::cout << "per-instance editor restore order" << std::endl;
    struct HostListener : juce::AudioProcessorListener
    {
        int sizeChanges = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (details.nonParameterStateChanged) ++sizeChanges;
        }
    } host;
    GaldrAudioProcessor a, b;
    // Model the wrapper's full editor lifecycle: JUCE requires the host to
    // unregister an active editor before deleting it.
    const auto deleteEditor = [](juce::AudioProcessorEditor* editor)
    {
        if (editor != nullptr)
        {
            editor->getAudioProcessor()->editorBeingDeleted(editor);
            delete editor;
        }
    };
    std::unique_ptr<juce::AudioProcessorEditor, decltype(deleteEditor)>
        editorA(a.createEditorAndMakeActive(), deleteEditor),
        editorB(b.createEditorAndMakeActive(), deleteEditor);
    a.addListener(&host);
    editorA->setSize(1098, 909);
    check(host.sizeChanges > 0, "resize notifies a host that caches plugin state");
    a.removeListener(&host);
    editorB->setSize(1464, 1212);
    juce::MemoryBlock stateA, stateB;
    a.getStateInformation(stateA);
    b.getStateInformation(stateB);
    editorA->setSize(813, 673);
    editorB->setSize(813, 673);
    // Bitwig can create editors before restoring each instance's host state.
    b.setStateInformation(stateB.getData(), (int) stateB.getSize());
    a.setStateInformation(stateA.getData(), (int) stateA.getSize());
    check(editorA->getWidth() == 1098 && editorA->getHeight() == 909,
          "state restore resizes an already-open first editor");
    check(editorB->getWidth() == 1464 && editorB->getHeight() == 1212,
          "second editor restores its independent size");
    editorA.reset();
    editorB.reset();
    editorA.reset(a.createEditorAndMakeActive());
    editorB.reset(b.createEditorAndMakeActive());
    check(editorA->getWidth() == 1098 && editorB->getWidth() == 1464,
          "both sizes survive closing and reopening editors");
}

void testMidiLearn()
{
    std::cout << "midi learn and cc map persistence" << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    p.prepareToPlay(sr, 256);

    p.armMidiLearn(pid::cutoff);
    check(p.isMidiLearnArmed(), "learn armed");

    render(p, sr, 256, 0.01, { { 0, juce::MidiMessage::controllerEvent(1, 74, 64) } });
    check(! p.isMidiLearnArmed(), "first cc consumes the armed learn");
    check(p.midiCCFor(pid::cutoff) == 74, "cutoff bound to cc 74");

    render(p, sr, 256, 0.01, { { 0, juce::MidiMessage::controllerEvent(1, 74, 127) } });
    check(std::abs(p.apvts.getParameter(pid::cutoff)->getValue() - 1.0f) < 1.0e-4f,
          "mapped cc drives the parameter");

    // host sessions carry the map, preset files must not
    auto full = p.captureFullState();
    check(full.getChildWithName("MIDIMAP").isValid(), "full state stores the map");
    check(! p.capturePresetState().getChildWithName("MIDIMAP").isValid(),
          "preset state omits the map");

    GaldrAudioProcessor b;
    b.applyStateTree(full);
    check(b.midiCCFor(pid::cutoff) == 74, "map survives a session round-trip");

    b.applyStateTree(b.capturePresetState());
    check(b.midiCCFor(pid::cutoff) == 74, "loading a preset keeps the controller setup");
}

void testTuningParser()
{
    std::cout << "scala parser" << std::endl;
    galdr::Tuning t;

    check(std::abs(t.freqs[69] - 440.0f) < 0.01f, "12-TET anchors A4 at 440 Hz");
    check(std::abs(t.freqs[72] / t.freqs[60] - 2.0f) < 1.0e-4f, "octave doubles");

    // 12-TET written out as cents must reproduce the default table
    juce::String twelve("! comment\ntwelve\n12\n");
    for (int i = 1; i <= 12; ++i)
        twelve << juce::String(i * 100) << ".0\n";
    galdr::Tuning c;
    check(c.loadSclText(twelve, "twelve"), "cents scale parses");
    bool same = true;
    for (int n = 0; n < 128; ++n)
        same = same && std::abs(c.freqs[n] / t.freqs[n] - 1.0f) < 1.0e-4f;
    check(same, "12 x 100 cents matches 12-TET across the range");

    galdr::Tuning r;
    check(r.loadSclText("fifth\n2\n3/2\n2/1\n", "fifth"), "ratio scale parses");
    check(std::abs(r.freqs[61] / r.freqs[60] - 1.5f) < 1.0e-4f, "3/2 lands a just fifth");
    check(std::abs(r.freqs[62] / r.freqs[60] - 2.0f) < 1.0e-4f, "2/1 closes the octave");
    check(std::abs(r.freqs[60] - 261.6256f) < 0.01f, "middle C stays anchored");

    galdr::Tuning bad;
    check(! bad.loadSclText("", "empty"), "empty file rejected");
    check(! bad.loadSclText("desc\n0\n", "zero"), "zero notes rejected");
    check(! bad.loadSclText("desc\n2\n0/4\n2/1\n", "ratio"), "non-positive ratio rejected");
    check(std::abs(bad.freqs[69] - 440.0f) < 0.01f, "failed load leaves the table untouched");
}

void testNoteLifecycle()
{
    std::cout << "note lifecycle" << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    neutralise(p);
    setParam(p, pid::osc1Wave, 4.0f); // sine
    setParam(p, pid::release, 0.05f);
    p.prepareToPlay(sr, 512);

    auto out = render(p, sr, 512, 2.0, {
        { (int) (0.5 * sr), juce::MidiMessage::noteOn(1, 69, 0.8f) },
        { (int) (1.0 * sr), juce::MidiMessage::noteOff(1, 69) },
    });

    check(peakIn(out, sr, 0.1, 0.45) < 1.0e-4f, "silent before the note");
    check(peakIn(out, sr, 0.6, 0.95) > 0.02f, "sounding while held");
    check(peakIn(out, sr, 1.4, 1.9) < 1.0e-3f, "silent again after the release");
}

void testPitchAccuracy()
{
    std::cout << "oscillator pitch" << std::endl;
    for (const double sr : { 44100.0, 48000.0, 96000.0 })
        for (const int note : { 57, 69, 81 })
        {
            GaldrAudioProcessor p;
            neutralise(p);
            setParam(p, pid::osc1Wave, 4.0f); // sine
            p.prepareToPlay(sr, 512);

            auto out = render(p, sr, 512, 1.0,
                              { { 0, juce::MidiMessage::noteOn(1, note, 0.8f) } });

            const float expected = 440.0f * std::exp2((float) (note - 69) / 12.0f);
            const float got = measureFreq(out, sr, 0.3, 0.9);
            check(std::abs(got / expected - 1.0f) < 0.005f,
                  "note " + juce::String(note) + " at " + juce::String((int) sr)
                      + " Hz plays " + juce::String(expected, 1) + " Hz (got "
                      + juce::String(got, 2) + ")");
        }
}

void testTuningIntegration()
{
    std::cout << "microtuning end to end" << std::endl;
    const double sr = 48000.0;

    juce::String edo24("24-EDO\n24\n");
    for (int i = 1; i <= 24; ++i)
        edo24 << juce::String(i * 50) << ".0\n";
    auto file = juce::File::createTempFile("scl");
    file.replaceWithText(edo24);

    GaldrAudioProcessor p;
    neutralise(p);
    setParam(p, pid::osc1Wave, 4.0f);
    p.prepareToPlay(sr, 512);
    check(p.loadTuning(file), "loads a 24-EDO .scl file");

    // note 69 is 9 quarter-tone steps above the middle C anchor
    const float expected = 261.6255653f * std::exp2(450.0f / 1200.0f);
    auto out = render(p, sr, 512, 1.0, { { 0, juce::MidiMessage::noteOn(1, 69, 0.8f) } });
    check(std::abs(measureFreq(out, sr, 0.3, 0.9) / expected - 1.0f) < 0.005f,
          "quarter-tone table retunes the voices");

    // the state embeds the .scl text: restoring must not need the file
    auto state = p.captureFullState();
    file.deleteFile();

    GaldrAudioProcessor b;
    neutralise(b);
    setParam(b, pid::osc1Wave, 4.0f);
    b.applyStateTree(state);
    b.prepareToPlay(sr, 512);
    check(b.getTuningName() == p.getTuningName(), "tuning name survives the round-trip");
    auto out2 = render(b, sr, 512, 1.0, { { 0, juce::MidiMessage::noteOn(1, 69, 0.8f) } });
    check(std::abs(measureFreq(out2, sr, 0.3, 0.9) / expected - 1.0f) < 0.005f,
          "embedded tuning restores without the original file");

    b.resetTuning();
    auto out3 = render(b, sr, 512, 1.0, { { 0, juce::MidiMessage::noteOn(1, 69, 0.8f) } });
    check(std::abs(measureFreq(out3, sr, 0.3, 0.9) / 440.0f - 1.0f) < 0.005f,
          "reset returns to 12-TET");
}

void testMonoPriority()
{
    std::cout << "mono note priority" << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    neutralise(p);
    setParam(p, pid::osc1Wave, 4.0f);
    setParam(p, pid::voiceMode, 1.0f); // mono
    p.prepareToPlay(sr, 512);

    auto out = render(p, sr, 512, 2.1, {
        { (int) (0.05 * sr), juce::MidiMessage::noteOn(1, 57, 0.8f) },
        { (int) (0.70 * sr), juce::MidiMessage::noteOn(1, 64, 0.8f) },
        { (int) (1.40 * sr), juce::MidiMessage::noteOff(1, 64) },
    });

    check(std::abs(measureFreq(out, sr, 0.3, 0.6) / 220.0f - 1.0f) < 0.005f,
          "first note sounds alone");
    check(std::abs(measureFreq(out, sr, 0.9, 1.3) / 329.63f - 1.0f) < 0.005f,
          "newer note takes the voice");
    check(std::abs(measureFreq(out, sr, 1.7, 2.05) / 220.0f - 1.0f) < 0.005f,
          "releasing it falls back to the held note");
}

void testArpTiming(int blockSize)
{
    std::cout << "arpeggiator timing, block " << blockSize << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    neutralise(p);
    setParam(p, pid::osc1Wave, 4.0f);
    setParam(p, pid::attack, 0.001f);
    setParam(p, pid::release, 0.001f);
    setParam(p, pid::arpMode, 1.0f); // up
    setParam(p, pid::arpRate, 3.0f); // 1/8 at the default 120 bpm = 0.25 s
    setParam(p, pid::arpGate, 0.5f);
    p.prepareToPlay(sr, blockSize);

    auto out = render(p, sr, blockSize, 2.0,
                      { { 100, juce::MidiMessage::noteOn(1, 60, 0.8f) } });

    // onset = a 1 ms window above -34 dB after three windows of silence
    const int win = (int) (0.001 * sr);
    std::vector<float> env;
    for (int i = 0; i + win <= (int) out.size(); i += win)
    {
        float m = 0.0f;
        for (int k = 0; k < win; ++k)
            m = juce::jmax(m, std::abs(out[(size_t) (i + k)]));
        env.push_back(m);
    }
    std::vector<double> onsets;
    for (int k = 3; k < (int) env.size(); ++k)
        if (env[(size_t) k] > 0.02f && env[(size_t) (k - 1)] < 0.005f
            && env[(size_t) (k - 2)] < 0.005f && env[(size_t) (k - 3)] < 0.005f)
            onsets.push_back(k * 0.001);

    check((int) onsets.size() >= 6, "at least six steps fire in two seconds (got "
                                        + juce::String((int) onsets.size()) + ")");
    bool spaced = onsets.size() >= 2;
    for (size_t i = 1; i < onsets.size(); ++i)
        spaced = spaced && std::abs(onsets[i] - onsets[i - 1] - 0.25) < 0.01;
    check(spaced, "steps land a quarter second apart");
}

void testDelaySync()
{
    std::cout << "delay tempo sync" << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    neutralise(p);
    setParam(p, pid::osc1Wave, 4.0f);
    setParam(p, pid::attack, 0.001f);
    setParam(p, pid::decay, 0.03f);
    setParam(p, pid::sustain, 0.0f);
    setParam(p, pid::release, 0.001f);
    setParam(p, pid::delayMix, 1.0f);
    setParam(p, pid::delayFb, 0.0f);
    setParam(p, pid::delaySync, 4.0f); // 1/4 at the default 120 bpm = 0.5 s
    p.prepareToPlay(sr, 512);

    auto out = render(p, sr, 512, 1.4, {
        { (int) (0.3 * sr), juce::MidiMessage::noteOn(1, 69, 0.9f) },
        { (int) (0.4 * sr), juce::MidiMessage::noteOff(1, 69) },
    });

    // the direct burst is the global peak; the echo is the peak well after it
    int direct = 0;
    float best = 0.0f;
    for (int i = 0; i < (int) out.size(); ++i)
        if (std::abs(out[(size_t) i]) > best)
        {
            best = std::abs(out[(size_t) i]);
            direct = i;
        }
    int echo = direct;
    best = 0.0f;
    for (int i = direct + (int) (0.3 * sr); i < (int) out.size(); ++i)
        if (std::abs(out[(size_t) i]) > best)
        {
            best = std::abs(out[(size_t) i]);
            echo = i;
        }
    check(std::abs((echo - direct) - (int) (0.5 * sr)) < (int) (0.01 * sr),
          "quarter-note echo lands half a second behind the note");
}

void testFactoryPresets()
{
    std::cout << "factory presets render" << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    bool finite = true;
    juce::String culprit;

    for (int i = 0; i < (int) presets::all().size(); ++i)
    {
        presets::apply(p.apvts, i);
        p.prepareToPlay(sr, 512);
        auto out = render(p, sr, 512, 0.9, {
            { (int) (0.05 * sr), juce::MidiMessage::noteOn(1, 48, 0.8f) },
            { (int) (0.05 * sr), juce::MidiMessage::noteOn(1, 55, 0.8f) },
            { (int) (0.05 * sr), juce::MidiMessage::noteOn(1, 60, 0.8f) },
            { (int) (0.45 * sr), juce::MidiMessage::noteOff(1, 48) },
            { (int) (0.45 * sr), juce::MidiMessage::noteOff(1, 55) },
            { (int) (0.45 * sr), juce::MidiMessage::noteOff(1, 60) },
        });
        float worst = 0.0f;
        if (! allFinite(out, worst))
        {
            finite = false;
            culprit = presets::all()[(size_t) i].name;
        }
    }
    check(finite, juce::String((int) presets::all().size())
                      + " presets all stay finite and bounded"
                      + (finite ? "" : " (first offender: " + culprit + ")"));
}

void testMonoBus()
{
    std::cout << "mono output bus" << std::endl;
    const double sr = 48000.0;
    GaldrAudioProcessor p;
    auto layout = p.getBusesLayout();
    layout.outputBuses.getReference(0) = juce::AudioChannelSet::mono();
    check(p.setBusesLayout(layout), "mono layout accepted");
    setParam(p, pid::revMix, 0.5f);
    setParam(p, pid::delayMix, 0.3f);
    setParam(p, pid::chorusMix, 0.5f);
    p.prepareToPlay(sr, 512);

    auto out = render(p, sr, 512, 0.6, {
        { 0, juce::MidiMessage::noteOn(1, 60, 0.8f) },
        { (int) (0.3 * sr), juce::MidiMessage::noteOff(1, 60) },
    });
    float worst = 0.0f;
    check(allFinite(out, worst) && peakIn(out, sr, 0.05, 0.3) > 0.01f,
          "renders sound through the whole chain on one channel");
}

void testFiniteness()
{
    std::cout << "finiteness under extreme settings" << std::endl;
    for (const auto [sr, blockSize] : { std::pair { 44100.0, 64 }, { 96000.0, 2048 } })
    {
        GaldrAudioProcessor p;
        setParam(p, pid::osc1Wave, 5.0f); // wavetable
        setParam(p, pid::osc1Uni, 7.0f);
        setParam(p, pid::osc1Det, 100.0f);
        setParam(p, pid::osc1Spread, 1.0f);
        setParam(p, pid::osc1Lvl, 1.0f);
        setParam(p, pid::osc2Wave, 2.0f);
        setParam(p, pid::osc2Uni, 7.0f);
        setParam(p, pid::osc2Semi, 12.0f);
        setParam(p, pid::osc2Lvl, 1.0f);
        setParam(p, pid::subLvl, 1.0f);
        setParam(p, pid::noiseLvl, 1.0f);
        setParam(p, pid::fmAmt, 1.0f);
        setParam(p, pid::oscSync, 1.0f);
        setParam(p, pid::driftAmt, 1.0f);
        setParam(p, pid::filterType, 4.0f); // formant
        setParam(p, pid::cutoff, 20000.0f);
        setParam(p, pid::resonance, 1.0f);
        setParam(p, pid::filterDrive, 1.0f);
        setParam(p, pid::fEnvAmt, -1.0f);
        setParam(p, pid::keytrack, 1.0f);
        setParam(p, pid::glide, 1.0f);
        setParam(p, pid::lfo1Shape, 4.0f); // S&H
        setParam(p, pid::lfo1Rate, 20.0f);
        setParam(p, pid::lfo1Depth, 1.0f);
        setParam(p, pid::lfo2Rate, 20.0f);
        setParam(p, pid::lfo2Depth, 1.0f);
        for (int s = 0; s < GaldrVoice::numModSlots; ++s)
        {
            setParam(p, pid::modSrc[s], (float) (1 + s % 8));
            setParam(p, pid::modDst[s], (float) (1 + s * 2 % 15));
            setParam(p, pid::modAmt[s], s % 2 == 0 ? 1.0f : -1.0f);
        }
        setParam(p, pid::distType, 3.0f); // grim
        setParam(p, pid::distDrive, 1.0f);
        setParam(p, pid::crushBits, 2.0f);
        setParam(p, pid::crushRate, 50.0f);
        setParam(p, pid::chorusDepth, 1.0f);
        setParam(p, pid::chorusMix, 1.0f);
        setParam(p, pid::tremDepth, 1.0f);
        setParam(p, pid::tremRate, 30.0f);
        setParam(p, pid::delayTime, 0.02f);
        setParam(p, pid::delayFb, 0.95f);
        setParam(p, pid::delayMix, 1.0f);
        setParam(p, pid::revSize, 1.0f);
        setParam(p, pid::revShimmer, 1.0f);
        setParam(p, pid::revMix, 1.0f);
        setParam(p, pid::bzDensity, 200.0f);
        setParam(p, pid::bzSize, 0.5f);
        setParam(p, pid::bzLvl, 1.0f);
        setParam(p, pid::bzGate, 1.0f); // free-running
        setParam(p, pid::rmFreq, 5000.0f);
        setParam(p, pid::rmMix, 1.0f);
        setParam(p, pid::gain, 1.0f);
        p.prepareToPlay(sr, blockSize);

        // a storm of notes, bends, pressure and mapped controllers
        juce::Random rng(1234);
        std::vector<Event> events;
        for (int i = 0; i < 120; ++i)
        {
            const int at = rng.nextInt((int) (1.5 * sr));
            const int note = 24 + rng.nextInt(72);
            switch (rng.nextInt(5))
            {
                case 0: events.push_back({ at, juce::MidiMessage::noteOn(1, note, 0.5f + 0.5f * rng.nextFloat()) }); break;
                case 1: events.push_back({ at, juce::MidiMessage::noteOff(1, note) }); break;
                case 2: events.push_back({ at, juce::MidiMessage::pitchWheel(1, rng.nextInt(16384)) }); break;
                case 3: events.push_back({ at, juce::MidiMessage::controllerEvent(1, 1, rng.nextInt(128)) }); break;
                default: events.push_back({ at, juce::MidiMessage::channelPressureChange(1, rng.nextInt(128)) }); break;
            }
        }

        auto out = render(p, sr, blockSize, 1.6, events);
        float worst = 0.0f;
        const bool finite = allFinite(out, worst);
        // a silent render would pass the finite check while stressing nothing
        check(finite && worst > 1.0e-3f,
              "output stays live, finite and bounded at " + juce::String((int) sr)
                  + " Hz, block " + juce::String(blockSize)
                  + " (worst " + juce::String(worst, 4) + ")");
    }
}

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;
    std::cout << "Dyrekreds headless" << std::endl;

    testLongSampleWaveform();
    testSampleLoading();
    testStateRoundTrip();
    testEditorRestoreOrder();
    testMidiLearn();
    testTuningParser();
    testNoteLifecycle();
    testPitchAccuracy();
    testTuningIntegration();
    testMonoPriority();
    testArpTiming(128);
    testArpTiming(1024);
    testDelaySync();
    testFactoryPresets();
    testMonoBus();
    testFiniteness();

    if (failures == 0)
    {
        std::cout << "ALL TESTS PASSED" << std::endl;
        return 0;
    }
    std::cout << failures << " FAILURE(S)" << std::endl;
    return 1;
}
