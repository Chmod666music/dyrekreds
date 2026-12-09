// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Andrea De Murtas

#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include "Params.h"
#include "GaldrVoice.h"
#include "DarkReverb.h"
#include "Blizzard.h"
#include "ScalaTuning.h"
#include "SampleData.h"
#include "Visualizers.h"

class GaldrAudioProcessor : public juce::AudioProcessor,
                            private juce::AudioProcessorValueTreeState::Listener,
                            private juce::AsyncUpdater
{
public:
    GaldrAudioProcessor();
    ~GaldrAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    void setLastEditorSize(int width, int height, bool notifyHost = false) noexcept;
    juce::Point<int> getLastEditorSize() const noexcept;

    bool loadTuning(const juce::File& sclFile);
    void resetTuning();
    juce::String getTuningName() const { return tuning.name; }
        // Sample files are decoded on the calling thread and published atomically.
    dyrekreds::SampleLoadResult loadSample(const juce::File& file);
    void clearSample();
    std::shared_ptr<const dyrekreds::SampleData> currentSample() const;
    juce::String getSampleName() const;
    juce::String getSampleAnalysis() const;
    float getGranularPlayhead() const noexcept
{
    return granularPlayhead.load(std::memory_order_relaxed);
}
    float getGranularDisplayPosition() const noexcept
    {
        if (granularVoiceActive.load(std::memory_order_relaxed))
            return getGranularPlayhead();

        if (const auto* position = apvts.getRawParameterValue(pid::grainPosition))
        {
            const auto start = apvts.getRawParameterValue(pid::sampleStart)
                                   ->load(std::memory_order_relaxed);
            const auto end = apvts.getRawParameterValue(pid::sampleEnd)
                                 ->load(std::memory_order_relaxed);
            const auto rangeStart = juce::jmin(start, end);
            const auto rangeEnd = juce::jmax(start, end);
            return juce::jmap(position->load(std::memory_order_relaxed),
                              rangeStart, rangeEnd);
        }

        return 0.0f;
    }

    // Versioned state. captureFullState is what the host stores; preset files
    // use capturePresetState (no MIDI map: controller setup is not a sound).
    // applyStateTree migrates old versions and restores tuning and mappings.
    static constexpr int stateVersion = 6;
    juce::ValueTree captureFullState();
    juce::ValueTree capturePresetState();
    void applyStateTree(juce::ValueTree tree);

    // MIDI learn: arm a parameter, the next incoming CC binds to it.
    void armMidiLearn(const juce::String& paramID);
    void cancelMidiLearn()          { midiLearnTarget.store(nullptr); }
    bool isMidiLearnArmed() const   { return midiLearnTarget.load() != nullptr; }
    int  midiCCFor(const juce::String& paramID) const;
    void clearMidiCC(const juce::String& paramID);

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState apvts;
    juce::MidiKeyboardState keyboardState;
    galdr::VisFifo scopeFifo, spectrumFifo;
    std::atomic<bool> presetDirty { false };

private:
    void parameterChanged(const juce::String&, float) override { presetDirty.store(true); }
    static void migrateState(juce::ValueTree& state, int fromVersion);
    void updateSettings(int numSamples);
    void scanMidiControllers(const juce::MidiBuffer&);
    void processArp(juce::MidiBuffer&, int numSamples);
    void updateGlobalMods();
    void applyDistortion(juce::AudioBuffer<float>&, double sampleRate);
    void applyCrusher(juce::AudioBuffer<float>&, int osFactor);
    void applyRingMod(juce::AudioBuffer<float>&, double sampleRate);
    void applyTremolo(juce::AudioBuffer<float>&);
    void applyDelay(juce::AudioBuffer<float>&);
    void applyReverbAndGain(juce::AudioBuffer<float>&);

    float raw(const char* id) const { return apvts.getRawParameterValue(id)->load(); }
    float lfoShapeValue(int shape, float phase, float& held, bool wrapped);

    GaldrSynth synth;
    GaldrVoice::Settings settings;
    galdr::Tuning tuning;
    std::shared_ptr<const dyrekreds::SampleData> sampleData;
    std::atomic<float> granularPlayhead { 0.0f };
    std::atomic<bool> granularVoiceActive { false };
    void handleAsyncUpdate() override;
    bool restoringEditorSize = false;
    std::atomic<int> editorWidth { 813 };
    std::atomic<int> editorHeight { 673 };

    // MIDI CC -> parameter map, written on the message thread, read per block.
    std::atomic<juce::RangedAudioParameter*> midiCCMap[128] {};
    std::atomic<juce::RangedAudioParameter*> midiLearnTarget { nullptr };

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::dsp::Chorus<float> chorus;
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear> delayLine { 192000 * 2 };
    galdr::DarkReverb darkReverb;
    galdr::Blizzard blizzard;

    juce::SmoothedValue<float> delaySamplesSm, gainSm;
    juce::Random lfoRng;

    double sr = 44100.0;
    float hostBpm = 120.0f;
    float rmPhase = 0.0f;
    float lfo1Phase = 0.0f, lfo2Phase = 0.0f, tremPhase = 0.0f;
    float lfo1Held = 0.0f, lfo2Held = 0.0f;
    float tremSmooth = 1.0f, tremCoeff = 0.05f;
    float toneState[2] { 0.0f, 0.0f };
    float crushHeld[2] { 0.0f, 0.0f };
    int   crushCount[2] { 0, 0 };
    int   prevVoiceMode = 0;

    // controllers and global mod-matrix values
    std::atomic<juce::uint32> noteSerial { 0 };
    float modWheel = 0.0f, globalPressure = 0.0f;
    float lastVelocity = 0.0f, lastRandom = 0.0f, lastEnv3 = 0.0f, lastFiltEnv = 0.0f;
    float rmFreqModOct = 0.0f, tremDepthMod = 0.0f, delayMixMod = 0.0f;
    float revMixMod = 0.0f, bzLvlMod = 0.0f;
    float bzGateEnv = 0.0f;

    // arpeggiator
    struct ArpState
    {
        juce::SortedSet<int> held;
        juce::Array<int> heldOrder;
        float velocities[128] {};
        int samplesToNext = 0;
        int gateSamplesLeft = -1;
        int lastNote = -1;
        int step = 0;
        juce::Random rng;
    } arp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(GaldrAudioProcessor)
};
