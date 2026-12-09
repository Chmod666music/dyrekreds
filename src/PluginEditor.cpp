// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Andrea De Murtas

#include "PluginEditor.h"

namespace
{
constexpr int baseW = 1220;
constexpr int baseH = 1010;

juce::File sampleFolderPreference()
{
    return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
        .getChildFile("Fuimadane")
        .getChildFile("Dyrekreds")
        .getChildFile("last-sample-folder.txt");
}

juce::File lastSampleFolder()
{
    const auto path = sampleFolderPreference().loadFileAsString().trim();
    if (path.isNotEmpty())
    {
        const juce::File folder(path);
        if (folder.isDirectory())
            return folder;
    }
    return juce::File::getSpecialLocation(juce::File::userMusicDirectory);
}

void rememberSampleFolder(const juce::File& sample)
{
    const auto folder = sample.getParentDirectory();
    if (folder.isDirectory()
        && sampleFolderPreference().getParentDirectory().createDirectory().wasOk())
        sampleFolderPreference().replaceWithText(folder.getFullPathName());
}

const char* tipFor(const juce::String& id)
{
    static const std::map<juce::String, const char*> tips = {
        { pid::osc1Uni,    "Stacked detuned copies of the oscillator: the wall of saws" },
        { pid::osc1Det,    "Unison detune in cents" },
        { pid::osc1Morph,  "Wavetable position: sine, triangle, saw, square, grim (Wavetable mode)" },
        { pid::osc2Morph,  "Wavetable position: sine, triangle, saw, square, grim (Wavetable mode)" },
        { pid::osc2Semi,   "+7 semitones gives a power-chord drone" },
        { pid::fmAmt,      "Osc 2 frequency-modulates osc 1: bells, screams, metal" },
        { pid::oscSync,    "Hard-syncs osc 1 to osc 2's cycle: aggressive ripping timbres" },
        { pid::driftAmt,   "Slow random pitch drift per voice: old hardware instability" },
        { pid::filterDrive,"Saturation before the filter" },
        { pid::vowel,      "Vowel morph A-E-I-O-U (Formant filter type only)" },
        { pid::crushBits,  "Bit depth reduction" },
        { pid::crushRate,  "Sample-rate divider: the necro knob" },
        { pid::tremRate,   "13-16 Hz feels like tremolo picking" },
        { pid::glide,      "Portamento time between notes" },
        { pid::bendRange,  "Pitch-bend range in semitones; set 48 for MPE controllers" },
        { pid::rmFreq,     "Ring modulator carrier frequency" },
        { pid::rmMix,      "Ring modulator amount" },
        { pid::fEnvAmt,    "How much the filter envelope moves the cutoff (bipolar)" },
        { pid::keytrack,   "Cutoff follows the played note" },
        { pid::lfo1Depth,  "Vibrato depth (up to one semitone)" },
        { pid::lfo2Depth,  "Cutoff sweep depth" },
        { pid::lfo1Sync,   "Locks the rate to the host tempo" },
        { pid::lfo2Sync,   "Locks the rate to the host tempo" },
        { pid::tremSync,   "Locks the rate to the host tempo" },
        { pid::delaySync,  "Locks the delay time to the host tempo" },
        { pid::voiceMode,  "Poly, mono retrigger, or legato (slides without retriggering)" },
        { pid::bzGate,     "Gated: blows only while notes sound. Free: continuous drone" },
        { pid::bzDensity,  "Grains per second of the snowstorm layer" },
        { pid::bzPitch,    "Centre frequency of the grains" },
        { pid::bzSpread,   "Random pitch and stereo scatter of the grains" },
        { pid::sampleSpeed,"Playback duration without changing pitch" },
        { pid::samplePitch,"Sample transposition without changing duration" },
        { pid::stretchMode,"Transient preservation for time-stretched samples" },
        { pid::revPre,     "Predelay before the cavern answers" },
        { pid::revShimmer, "Feeds the tail back one octave up: a spectral choir rising" },
        { pid::arpMode,    "Arpeggiator pattern; Off disables it" },
        { pid::arpRate,    "Arp step length, locked to the host tempo" },
        { pid::arpGate,    "How much of each step the note sustains" },
    };
    auto it = tips.find(id);
    return it != tips.end() ? it->second : nullptr;
}
} // namespace

GaldrAudioProcessorEditor::GaldrAudioProcessorEditor(GaldrAudioProcessor& p)
    : AudioProcessorEditor(&p),
      processorRef(p),
      keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard),
      scope(p.scopeFifo),
    sampleWaveform(
    [&p] { return p.currentSample(); },
    [&p] { return p.getGranularDisplayPosition(); },
    *p.apvts.getParameter(pid::grainPosition),
    *p.apvts.getParameter(pid::grainSpread),
    *p.apvts.getParameter(pid::sampleStart),
    *p.apvts.getParameter(pid::sampleEnd)),
    spectrum(p.spectrumFifo, [&p] { return p.getSampleRate(); })
{
    sections.reserve(24);
    sampleWaveform.setFileDropHandler(
        [this](const juce::File& file) { loadSampleFile(file); });

    // ---- row 1: sound sources and filter
    {
        auto& s = addSection("Oscillator I", { 12, 80, 280, 238 });
        auto& c = comboRow(s);
        addCombo(c, pid::osc1Wave);
        addCombo(c, pid::oscSync);
        auto& r1 = knobRow(s);
        addKnob(r1, pid::osc1Oct, "Octave");
        addKnob(r1, pid::osc1Uni, "Unison");
        addKnob(r1, pid::osc1Det, "Detune", 0.72f);
        addKnob(r1, pid::fmAmt, "FM");
        auto& r2 = knobRow(s);
        addKnob(r2, pid::osc1Spread, "Spread", 0.72f);
        addKnob(r2, pid::osc1PW, "PW");
        addKnob(r2, pid::osc1Morph, "Morph");
        addKnob(r2, pid::osc1Lvl, "Level");
    }
    {
        auto& s = addSection("Oscillator II", { 300, 80, 280, 238 });
        addCombo(comboRow(s), pid::osc2Wave);
        auto& r1 = knobRow(s);
        addKnob(r1, pid::osc2Oct, "Octave");
        addKnob(r1, pid::osc2Semi, "Semi");
        addKnob(r1, pid::osc2Uni, "Unison");
        addKnob(r1, pid::osc2Det, "Detune", 0.72f);
        auto& r2 = knobRow(s);
        addKnob(r2, pid::osc2Spread, "Spread", 0.72f);
        addKnob(r2, pid::osc2PW, "PW");
        addKnob(r2, pid::osc2Morph, "Morph");
        addKnob(r2, pid::osc2Lvl, "Level");
    }
    {
        auto& s = addSection("Sub / Noise", { 588, 80, 112, 238 });
        auto& sub = comboRow(s);
        addCombo(sub, pid::subWave);
        addCombo(sub, pid::subOct);
        addCombo(comboRow(s), pid::noiseType);

        auto& levels = knobRow(s);
        addKnob(levels, pid::subLvl, "Sub");
        addKnob(levels, pid::noiseLvl, "Noise");
    }
    {
        auto& s = addSection("Sample", { 708, 80, 160, 238 });
        auto& modes = comboRow(s);
        addCombo(modes, pid::sampleMode);
        addCombo(modes, pid::stretchMode);

        auto& source = knobRow(s);
        addKnob(source, pid::sampleLvl, "Sample");
        addKnob(source, pid::sampleRoot, "Root");

        auto& playback = knobRow(s);
        addKnob(playback, pid::sampleSpeed, "Speed");
        addKnob(playback, pid::samplePitch, "Pitch");
    }
    {
        auto& s = addSection("Filter", { 876, 80, 332, 238 });
        addCombo(comboRow(s), pid::filterType);
        auto& r = knobRow(s);
        addKnob(r, pid::cutoff, "Cutoff");
        addKnob(r, pid::resonance, "Reso");
        addKnob(r, pid::filterDrive, "Drive");
        addKnob(r, pid::fEnvAmt, "Env Amt");
        addKnob(r, pid::keytrack, "Track");
        auto& r2 = knobRow(s);
        addKnob(r2, pid::vowel, "Vowel");
        addKnob(r2, pid::driftAmt, "Drift");
    }

    // ---- row 2: envelopes, lfos, performance
    {
        auto& s = addSection("Amp Envelope", { 12, 324, 240, 144 });
        auto& r = knobRow(s);
        addKnob(r, pid::attack, "Attack");
        addKnob(r, pid::decay, "Decay");
        addKnob(r, pid::sustain, "Sustain");
        addKnob(r, pid::release, "Release");
    }
    {
        auto& s = addSection("Filter Envelope", { 260, 324, 240, 144 });
        auto& r = knobRow(s);
        addKnob(r, pid::fAttack, "Attack");
        addKnob(r, pid::fDecay, "Decay");
        addKnob(r, pid::fSustain, "Sustain");
        addKnob(r, pid::fRelease, "Release");
    }
    {
        auto& s = addSection("LFO I / Vibrato", { 508, 324, 204, 144 });
        auto& c = comboRow(s);
        addCombo(c, pid::lfo1Shape);
        addCombo(c, pid::lfo1Sync);
        auto& r = knobRow(s);
        addKnob(r, pid::lfo1Rate, "Rate");
        addKnob(r, pid::lfo1Depth, "Depth");
    }
    {
        auto& s = addSection("LFO II / Filter", { 720, 324, 204, 144 });
        auto& c = comboRow(s);
        addCombo(c, pid::lfo2Shape);
        addCombo(c, pid::lfo2Sync);
        auto& r = knobRow(s);
        addKnob(r, pid::lfo2Rate, "Rate");
        addKnob(r, pid::lfo2Depth, "Depth");
    }
    {
        auto& s = addSection("Perform / Ring", { 932, 324, 276, 144 });
        addCombo(comboRow(s), pid::voiceMode);
        auto& r = knobRow(s);
        addKnob(r, pid::glide, "Glide", 1.55f);
        addKnob(r, pid::bendRange, "Bend");
        addKnob(r, pid::rmFreq, "RM Freq");
        addKnob(r, pid::rmMix, "RM Mix");
        addKnob(r, pid::gain, "Master");
    }

    // ---- row 3: fx chain
    {
        auto& s = addSection("Distortion", { 12, 474, 220, 144 });
        addCombo(comboRow(s), pid::distType);
        auto& r = knobRow(s);
        addKnob(r, pid::distDrive, "Drive");
        addKnob(r, pid::distTone, "Tone");
        addKnob(r, pid::distMix, "Mix");
    }
    {
        auto& s = addSection("Crusher", { 240, 474, 160, 144 });
        auto& r = knobRow(s);
        addKnob(r, pid::crushBits, "Bits");
        addKnob(r, pid::crushRate, "Downsmp");
        addKnob(r, pid::crushMix, "Mix");
    }
    {
        auto& s = addSection("Chorus", { 408, 474, 160, 144 });
        auto& r = knobRow(s);
        addKnob(r, pid::chorusRate, "Rate");
        addKnob(r, pid::chorusDepth, "Depth");
        addKnob(r, pid::chorusMix, "Mix");
    }
    {
        auto& s = addSection("Tremolo", { 576, 474, 160, 144 });
        auto& c = comboRow(s);
        addCombo(c, pid::tremShape);
        addCombo(c, pid::tremSync);
        auto& r = knobRow(s);
        addKnob(r, pid::tremRate, "Rate");
        addKnob(r, pid::tremDepth, "Depth");
    }
    {
        auto& s = addSection("Delay", { 744, 474, 164, 144 });
        addCombo(comboRow(s), pid::delaySync);
        auto& r = knobRow(s);
        addKnob(r, pid::delayTime, "Time");
        addKnob(r, pid::delayFb, "Feedb");
        addKnob(r, pid::delayMix, "Mix");
    }
    {
        auto& s = addSection("Reverb", { 916, 474, 292, 144 });
        auto& r = knobRow(s);
        addKnob(r, pid::revSize, "Size");
        addKnob(r, pid::revDamp, "Damp");
        addKnob(r, pid::revPre, "Pre");
        addKnob(r, pid::revWidth, "Width");
        addKnob(r, pid::revShimmer, "Shim");
        addKnob(r, pid::revMix, "Mix");
    }

    // ---- row 4: arpeggiator, third envelope, mod matrix
    {
        auto& s = addSection("Arpeggiator", { 12, 624, 300, 150 });
        auto& c = comboRow(s);
        addCombo(c, pid::arpMode);
        addCombo(c, pid::arpRate);
        auto& r = knobRow(s);
        addKnob(r, pid::arpOct, "Octaves");
        addKnob(r, pid::arpGate, "Gate");
    }
    {
        auto& s = addSection("Envelope 3", { 320, 624, 260, 150 });
        auto& r = knobRow(s);
        addKnob(r, pid::env3A, "Attack");
        addKnob(r, pid::env3D, "Decay");
        addKnob(r, pid::env3S, "Sustain");
        addKnob(r, pid::env3R, "Release");
    }
    {
        auto& s = addSection("Mod Matrix", { 588, 624, 620, 150 });
        for (int slot = 0; slot < GaldrVoice::numModSlots; slot += 2)
        {
            auto& r = comboRow(s);
            addCombo(r, pid::modSrc[slot]);
            addCombo(r, pid::modDst[slot]);
            addHSlider(r, pid::modAmt[slot]);
            addCombo(r, pid::modSrc[slot + 1]);
            addCombo(r, pid::modDst[slot + 1]);
            addHSlider(r, pid::modAmt[slot + 1]);
        }
    }

    // ---- row 5: blizzard, granular source and visualizers
{
    auto& s = addSection("Blizzard", { 12, 780, 300, 148 });
    addCombo(comboRow(s), pid::bzGate);

    auto& r = knobRow(s);
    addKnob(r, pid::bzDensity, "Density");
    addKnob(r, pid::bzSize, "Size");
    addKnob(r, pid::bzPitch, "Pitch");
    addKnob(r, pid::bzSpread, "Spread");
    addKnob(r, pid::bzLvl, "Level");
}
{
    {
    auto& s = addSection("Granular", { 320, 780, 300, 148 });

    addCombo(comboRow(s), pid::grainMotion);

    auto& r = knobRow(s);
    addKnob(r, pid::grainSize, "Size");
    addKnob(r, pid::grainDensity, "Density");
    addKnob(r, pid::grainPosition, "Position");
    addKnob(r, pid::grainSpread, "Spread");
    addKnob(r, pid::grainStereo, "Stereo");
}
}

    addCustomSection("Sample", { 628, 780, 280, 148 }, sampleWaveform);
    addCustomSection("Spectrum", { 916, 780, 292, 148 }, spectrum);

    // ---- preset browser and header controls
    presetBrowser = std::make_unique<PresetBrowser>(processorRef, lnf);
    addChildComponent(*presetBrowser);

    presetNameButton.setButtonText("Init");
    presetNameButton.setTooltip("Open the preset browser");
    presetNameButton.onClick = [this]
    {
        if (presetBrowser->isVisible())
            presetBrowser->setVisible(false);
        else
            presetBrowser->open(false);
    };
    addAndMakeVisible(presetNameButton);

    presetPrev.onClick = [this] { presetBrowser->step(-1); };
    presetNext.onClick = [this] { presetBrowser->step(1); };
    addAndMakeVisible(presetPrev);
    addAndMakeVisible(presetNext);

    saveButton.setTooltip("Save the current sound as a user preset");
    saveButton.onClick = [this] { presetBrowser->open(true); };
    addAndMakeVisible(saveButton);

    // ---- undo / redo
    undoButton.setTooltip("Undo (Ctrl+Z)");
    redoButton.setTooltip("Redo (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { processorRef.undoManager.undo(); };
    redoButton.onClick = [this] { processorRef.undoManager.redo(); };
    addAndMakeVisible(undoButton);
    addAndMakeVisible(redoButton);

    // ---- microtuning
    tuningButton.setButtonText(processorRef.getTuningName());
    tuningButton.setTooltip("Microtuning: load a Scala .scl file");
    tuningButton.onClick = [this]
    {
                juce::PopupMenu menu;
        menu.setLookAndFeel(&lnf);

        menu.addSectionHeader("CELESTIAL TUNING");
        menu.addItem(3,
                     "Active: " + processorRef.getTuningName(),
                     false,
                     false);
        menu.addSeparator();
        menu.addItem(1, "Load Scala scale (.scl)...");
        menu.addItem(2, "Return to 12-TET");
        const juce::Component::SafePointer<GaldrAudioProcessorEditor> safeThis(this);
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(tuningButton)
                              .withDeletionCheck(*this),
            [safeThis](int result)
            {
                if (safeThis == nullptr)
                    return;
                if (result == 1)
                {
                    safeThis->chooser = std::make_unique<juce::FileChooser>(
                        "Load Scala tuning",
                        juce::File::getSpecialLocation(juce::File::userDocumentsDirectory), "*.scl");
                    safeThis->chooser->launchAsync(juce::FileBrowserComponent::openMode
                                             | juce::FileBrowserComponent::canSelectFiles,
                                         [safeThis](const juce::FileChooser& fc)
                                         {
                                             if (safeThis == nullptr)
                                                 return;
                                             auto file = fc.getResult();
                                             if (file.existsAsFile() && safeThis->processorRef.loadTuning(file))
                                                 safeThis->tuningButton.setButtonText(safeThis->processorRef.getTuningName());
                                         });
                }
                else if (result == 2)
                {
                    safeThis->processorRef.resetTuning();
                    safeThis->tuningButton.setButtonText(safeThis->processorRef.getTuningName());
                }
            });
    };
    addAndMakeVisible(tuningButton);
    // ---- sample source
    updateSampleButton();

    sampleButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.setLookAndFeel(&lnf);

        const auto sampleName = processorRef.getSampleName();
        const bool hasSample = sampleName.isNotEmpty();

        menu.addSectionHeader("SAMPLE SOURCE");
        menu.addItem(3,
                     hasSample ? "Active: " + sampleName
                               : juce::String("No sample loaded"),
                     false,
                     false);
        menu.addSeparator();
        menu.addItem(1, "Load WAV, AIFF or MP3...");
        menu.addItem(2, "Clear sample", hasSample);

        const juce::Component::SafePointer<GaldrAudioProcessorEditor> safeThis(this);
        menu.showMenuAsync(
            juce::PopupMenu::Options().withTargetComponent(sampleButton)
                .withDeletionCheck(*this),
            [safeThis](int menuResult)
            {
                if (safeThis == nullptr)
                    return;
                if (menuResult == 1)
                {
                    safeThis->sampleChooser = std::make_unique<juce::FileChooser>(
                        "Load sample",
                        lastSampleFolder(),
                        "*.wav;*.aif;*.aiff;*.mp3");

                    safeThis->sampleChooser->launchAsync(
                        juce::FileBrowserComponent::openMode
                            | juce::FileBrowserComponent::canSelectFiles,
                        [safeThis](const juce::FileChooser& fc)
                        {
                            if (safeThis != nullptr)
                                safeThis->loadSampleFile(fc.getResult());
                        });
                }
                else if (menuResult == 2)
                {
                    safeThis->processorRef.clearSample();
                    safeThis->updateSampleButton();
                }
            });
    };

    addAndMakeVisible(sampleButton);


    // ---- keyboard
    keyboard.setColour(juce::MidiKeyboardComponent::whiteNoteColourId, juce::Colour(0xffc9c1b1));
    keyboard.setColour(juce::MidiKeyboardComponent::blackNoteColourId, juce::Colour(0xff111a20));
    keyboard.setColour(juce::MidiKeyboardComponent::keySeparatorLineColourId, juce::Colour(0xff4a4337));
    keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId,
                       theme::blood.withAlpha(0.22f));
    keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId,
                       theme::bloodBright.withAlpha(0.84f));
    keyboard.setColour(juce::MidiKeyboardComponent::textLabelColourId, theme::boneDim);
    keyboard.setColour(juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);
    keyboard.setLowestVisibleKey(36);
    addAndMakeVisible(keyboard);

    // Must come after the children exist: sliders snapshot their text-box
    // colours when notified of a look-and-feel change.
    setLookAndFeel(&lnf);
    tooltipWindow.setLookAndFeel(&lnf);

    // Read this before installing the constrainer: setResizeLimits may resize an
    // uninitialised editor and must not overwrite the processor's saved size.
    const auto savedSize = processorRef.getLastEditorSize();
    setResizable(true, false);
    getConstrainer()->setFixedAspectRatio((double) baseW / (double) baseH);
    setResizeLimits(baseW * 2 / 3, baseH * 2 / 3, baseW * 2, baseH * 2);
    setSize(juce::jlimit(baseW * 2 / 3, baseW * 2, savedSize.x),
            juce::jlimit(baseH * 2 / 3, baseH * 2, savedSize.y));

    setWantsKeyboardFocus(true);
    startTimerHz(4);
}

GaldrAudioProcessorEditor::~GaldrAudioProcessorEditor()
{
    tooltipWindow.setLookAndFeel(nullptr);
    setLookAndFeel(nullptr);
}

void GaldrAudioProcessorEditor::updateSampleButton()
{
    const auto name = processorRef.getSampleName();
    const bool hasSample = name.isNotEmpty();
    const auto loadedMarker = juce::String("Sample ")
                            + juce::String::charToString(0x2022);

    sampleButton.setButtonText(hasSample ? loadedMarker : juce::String("Sample"));
    sampleButton.setTooltip(
        hasSample ? "Loaded sample: " + name + "\n" + processorRef.getSampleAnalysis()
                  : juce::String("Load a WAV, AIFF or MP3 sample"));
}

void GaldrAudioProcessorEditor::loadSampleFile(const juce::File& file)
{
    if (! file.existsAsFile())
        return;

    const auto loadResult = processorRef.loadSample(file);
    if (loadResult)
    {
        rememberSampleFolder(file);
        updateSampleButton();
        return;
    }

    juce::AlertWindow::showMessageBoxAsync(
        juce::MessageBoxIconType::WarningIcon,
        "Sample import failed",
        loadResult.error);
}

    void GaldrAudioProcessorEditor::timerCallback()
{
    // Group the parameter edits since the last tick into one undoable step.
    processorRef.undoManager.beginNewTransaction();
    undoButton.setEnabled(processorRef.undoManager.canUndo());
    redoButton.setEnabled(processorRef.undoManager.canRedo());

    auto name = processorRef.apvts.state.getProperty("presetName").toString();
    if (name.isEmpty())
        name = "Init";
    if (processorRef.presetDirty.load())
        name += " *";
    presetNameButton.setButtonText(name);

    tuningButton.setButtonText(processorRef.getTuningName());
    const auto* sampleMode =
    processorRef.apvts.getRawParameterValue(pid::sampleMode);

    const bool granularEnabled =
    sampleMode != nullptr && sampleMode->load() >= 0.5f;

    for (auto& section : sections)
{
    if (section.title != "Granular")
        continue;

    if (section.enabled == granularEnabled)
        break;

    section.enabled = granularEnabled;

    for (auto& row : section.rows)
    {
        for (auto* component : row.comps)
            if (component != nullptr)
                component->setEnabled(granularEnabled);

        for (auto* label : row.labels)
            if (label != nullptr)
                label->setEnabled(granularEnabled);
    }

    repaint(section.bounds);
    break;
}
}

bool GaldrAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && presetBrowser->isVisible())
    {
        presetBrowser->setVisible(false);
        return true;
    }
    const auto cmd = juce::ModifierKeys::commandModifier;
    if (key == juce::KeyPress('z', cmd, 0))
        return processorRef.undoManager.undo();
    if (key == juce::KeyPress('z', cmd | juce::ModifierKeys::shiftModifier, 0)
        || key == juce::KeyPress('y', cmd, 0))
        return processorRef.undoManager.redo();
    return false;
}

void GaldrAudioProcessorEditor::showParamMenu(GaldrSlider& slider, const juce::String& paramID)
{
    auto* param = processorRef.apvts.getParameter(paramID);
    if (param == nullptr)
        return;

    const int mappedCC = processorRef.midiCCFor(paramID);
    const bool learning = processorRef.isMidiLearnArmed();

    juce::PopupMenu menu;
    menu.setLookAndFeel(&lnf);
    menu.addItem(1, "Reset to default");
    if (slider.getTextBoxPosition() != juce::Slider::NoTextBox)
        menu.addItem(2, "Enter value...");
    menu.addSeparator();
    if (learning)
        menu.addItem(5, "Cancel MIDI learn");
    else
        menu.addItem(3, "MIDI learn");
    if (mappedCC >= 0)
        menu.addItem(4, "Clear MIDI map (CC " + juce::String(mappedCC) + ")");

    juce::Component::SafePointer<GaldrAudioProcessorEditor> safeThis(this);
    juce::Component::SafePointer<juce::Slider> safeSlider(&slider);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(slider),
        [safeThis, safeSlider, param, paramID](int result)
        {
            if (safeThis == nullptr)
                return;
            switch (result)
            {
                case 1:
                    param->beginChangeGesture();
                    param->setValueNotifyingHost(param->getDefaultValue());
                    param->endChangeGesture();
                    break;
                case 2:
                    if (safeSlider != nullptr)
                        safeSlider->showTextBox();
                    break;
                case 3: safeThis->processorRef.armMidiLearn(paramID); break;
                case 4: safeThis->processorRef.clearMidiCC(paramID); break;
                case 5: safeThis->processorRef.cancelMidiLearn(); break;
                default: break;
            }
        });
}

GaldrAudioProcessorEditor::Section& GaldrAudioProcessorEditor::addSection(const juce::String& title,
                                                                          juce::Rectangle<int> baseBounds)
{
    auto& s = sections.emplace_back();
    s.title = title;
    s.baseBounds = baseBounds;
    s.bounds = baseBounds;
    return s;
}

GaldrAudioProcessorEditor::Section& GaldrAudioProcessorEditor::addCustomSection(
    const juce::String& title, juce::Rectangle<int> baseBounds, juce::Component& content)
{
    auto& s = addSection(title, baseBounds);
    s.custom = &content;
    addAndMakeVisible(content);
    return s;
}

GaldrAudioProcessorEditor::Row& GaldrAudioProcessorEditor::comboRow(Section& s)
{
    auto& r = s.rows.emplace_back();
    r.tall = false;
    return r;
}

GaldrAudioProcessorEditor::Row& GaldrAudioProcessorEditor::knobRow(Section& s)
{
    auto& r = s.rows.emplace_back();
    r.tall = true;
    return r;
}

void GaldrAudioProcessorEditor::addKnob(Row& row, const char* paramID, const juce::String& name,
                                        float width)
{
    auto* k = knobs.add(new Knob());
    k->slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 62, 14);
    k->slider.onRightClick = [this, k, id = juce::String(paramID)] { showParamMenu(k->slider, id); };
    if (auto* tip = tipFor(paramID))
        k->slider.setTooltip(tip);
    addAndMakeVisible(k->slider);

    k->label.setText(name, juce::dontSendNotification);
    k->label.setJustificationType(juce::Justification::centred);
    addAndMakeVisible(k->label);

    sliderAttachments.push_back(std::make_unique<SliderAttachment>(processorRef.apvts, paramID, k->slider));
    row.comps.push_back(&k->slider);
    row.labels.push_back(&k->label);
    row.widths.push_back(juce::jmax(0.1f, width));
}

void GaldrAudioProcessorEditor::addCombo(Row& row, const char* paramID)
{
    auto* c = combos.add(new juce::ComboBox());
    if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(processorRef.apvts.getParameter(paramID)))
        c->addItemList(choice->choices, 1);
    if (auto* tip = tipFor(paramID))
        c->setTooltip(tip);
    addAndMakeVisible(c);

    comboAttachments.push_back(std::make_unique<ComboBoxAttachment>(processorRef.apvts, paramID, *c));
    row.comps.push_back(c);
    row.labels.push_back(nullptr);
    row.widths.push_back(1.0f);
}

void GaldrAudioProcessorEditor::addHSlider(Row& row, const char* paramID)
{
    auto* s = hsliders.add(new GaldrSlider());
    s->setSliderStyle(juce::Slider::LinearHorizontal);
    s->setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
    s->setPopupDisplayEnabled(true, true, this);
    s->onRightClick = [this, s, id = juce::String(paramID)] { showParamMenu(*s, id); };
    addAndMakeVisible(s);

    sliderAttachments.push_back(std::make_unique<SliderAttachment>(processorRef.apvts, paramID, *s));
    row.comps.push_back(s);
    row.labels.push_back(nullptr);
    row.widths.push_back(1.0f);
}

void GaldrAudioProcessorEditor::layoutSection(Section& s, float scale)
{
    auto sc = [scale](int v) { return juce::roundToInt((float) v * scale); };

    if (s.custom != nullptr)
    {
        s.custom->setBounds(s.bounds.withTrimmedTop(sc(20)).reduced(sc(6), sc(4)));
        return;
    }

    int y = s.bounds.getY() + sc(20);
    for (auto& row : s.rows)
    {
        const int tallRows = (int) std::count_if(s.rows.begin(), s.rows.end(),
                                                [](const Row& r) { return r.tall; });
        const int shortRows = (int) s.rows.size() - tallRows;
        const int availableBodyHeight = s.bounds.getHeight() - sc(20)
                                      - shortRows * (sc(28) + 2);
        const int tallHeight = tallRows > 0
                                 ? juce::jmin(sc(94), availableBodyHeight / tallRows - 2)
                                 : sc(94);
        const int h = row.tall ? juce::jmax(sc(58), tallHeight) : sc(28);
        const int n = (int) row.comps.size();
        if (n == 0)
            continue;
        const int availableWidth = s.bounds.getWidth() - sc(12);
        const int x0 = s.bounds.getX() + sc(6);
        const float totalWeight = std::accumulate(row.widths.begin(), row.widths.end(), 0.0f);
        int usedWidth = 0;

        for (int i = 0; i < n; ++i)
        {
            const int cw = i == n - 1
                               ? availableWidth - usedWidth
                               : juce::roundToInt(availableWidth * row.widths[(size_t) i]
                                                  / totalWeight);
            juce::Rectangle<int> cell(x0 + usedWidth, y, cw, h);
            usedWidth += cw;
            if (row.tall)
            {
                row.labels[(size_t) i]->setBounds(cell.removeFromTop(sc(16)));
                if (auto* slider = dynamic_cast<juce::Slider*>(row.comps[(size_t) i]))
                    slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, sc(62), sc(14));
                row.comps[(size_t) i]->setBounds(cell.reduced(1, 0));
            }
            else
            {
                row.comps[(size_t) i]->setBounds(cell.reduced(sc(4), 2));
            }
        }
        y += h + 2;
    }
}

void GaldrAudioProcessorEditor::resized()
{
    processorRef.setLastEditorSize(getWidth(), getHeight(), true);
    const float scale = (float) getWidth() / (float) baseW;
    lnf.uiScale = scale;
    auto sc = [scale](int v) { return juce::roundToInt((float) v * scale); };

    for (auto& s : sections)
    {
        s.bounds = { sc(s.baseBounds.getX()), sc(s.baseBounds.getY()),
                     sc(s.baseBounds.getWidth()), sc(s.baseBounds.getHeight()) };
        layoutSection(s, scale);
    }
    sampleButton.setBounds(sc(360), sc(20), sc(110), sc(26));
    tuningButton.setBounds(sc(baseW - 690), sc(20), sc(104), sc(26));
    tuningButton.setBounds(sc(baseW - 690), sc(20), sc(104), sc(26));
    undoButton.setBounds(sc(baseW - 578), sc(20), sc(52), sc(26));
    redoButton.setBounds(sc(baseW - 522), sc(20), sc(52), sc(26));
    saveButton.setBounds(sc(baseW - 458), sc(20), sc(60), sc(26));
    presetPrev.setBounds(sc(baseW - 306), sc(20), sc(26), sc(26));
    presetNameButton.setBounds(sc(baseW - 276), sc(20), sc(240), sc(26));
    presetNext.setBounds(sc(baseW - 32), sc(20), sc(20), sc(26));

    keyboard.setKeyWidth(16.0f * scale);
    keyboard.setBounds(sc(12), sc(934), getWidth() - sc(24), sc(70));

    presetBrowser->setBounds(getLocalBounds());

    repaint();
}

void GaldrAudioProcessorEditor::paint(juce::Graphics& g)
{
    const auto w = (float) getWidth();
    const auto h = (float) getHeight();
    const float scale = w / (float) baseW;

    juce::ColourGradient sky(juce::Colour(0xff182832), 0.0f, 0.0f,
                         juce::Colour(0xff080d12), 0.0f, h, false);
    g.setGradientFill(sky);
    g.fillAll();

    drawRidge(g, 0.72f, 0.20f, 3, juce::Colour(0xff101a21));
    drawRidge(g, 0.86f, 0.14f, 5, juce::Colour(0xff17242b));

    juce::ColourGradient vignette(juce::Colours::transparentBlack, w * 0.5f, h * 0.45f,
                                  juce::Colour(0xaa000000), 0.0f, 0.0f, true);
    g.setGradientFill(vignette);
    g.fillAll();

    // header
    auto sc = [scale](int v) { return juce::roundToInt((float) v * scale); };

    // A faint horizon glow, echoing the warm light across the album series.
    juce::ColourGradient horizonGlow(
    theme::bloodBright.withAlpha(0.10f),
    (float) sc(500), (float) sc(42),
    juce::Colours::transparentBlack,
    (float) sc(500), (float) sc(125), true);

    g.setGradientFill(horizonGlow);
    g.fillRect(sc(400), 0, sc(300), sc(78));
    auto titleArea = juce::Rectangle<int>(sc(20), sc(8), sc(430), sc(40));
    g.setFont(lnf.getTitleFont(30.0f * scale));
    g.setColour(theme::blood.withAlpha(0.45f));
    g.drawText("D Y R E K R E D S", titleArea.translated(0, sc(1)),
           juce::Justification::centredLeft);
    g.setColour(theme::bone);
    g.drawText("D Y R E K R E D S", titleArea,
           juce::Justification::centredLeft);

    g.setFont(lnf.getBodyFont(12.0f * scale));
    g.setColour(theme::bone.withAlpha(0.62f));
    g.drawText("F U I M A D A N E", sc(22), sc(47), sc(300), sc(15),
           juce::Justification::centredLeft);
    // Dyrekreds celestial seal — a restrained echo of the album artwork.
    const juce::Point<float> sealCentre((float) sc(500), (float) sc(33));
    const float sealRadius = (float) sc(18);

    g.setColour(theme::outline.withAlpha(0.72f));
    g.drawEllipse(sealCentre.x - sealRadius, sealCentre.y - sealRadius,
              sealRadius * 2.0f, sealRadius * 2.0f, 1.0f * scale);
    g.drawEllipse(sealCentre.x - sealRadius * 0.62f,
              sealCentre.y - sealRadius * 0.62f,
              sealRadius * 1.24f, sealRadius * 1.24f, 1.0f * scale);

    for (int i = 0; i < 12; ++i)
    {
    const float angle = juce::MathConstants<float>::twoPi * (float) i / 12.0f;
    const float inner = sealRadius * 0.76f;
    const float outer = sealRadius * 0.96f;

    g.drawLine(sealCentre.x + std::cos(angle) * inner,
               sealCentre.y + std::sin(angle) * inner,
               sealCentre.x + std::cos(angle) * outer,
               sealCentre.y + std::sin(angle) * outer,
               1.0f * scale);
    }

    g.setColour(theme::bloodBright.withAlpha(0.82f));
    g.drawLine(sealCentre.x - sealRadius * 0.42f, sealCentre.y,
           sealCentre.x + sealRadius * 0.42f, sealCentre.y, 1.0f * scale);
    g.drawLine(sealCentre.x, sealCentre.y - sealRadius * 0.42f,
           sealCentre.x, sealCentre.y + sealRadius * 0.42f, 1.0f * scale);

    g.fillEllipse(sealCentre.x - 1.8f * scale,
              sealCentre.y - 1.8f * scale,
              3.6f * scale, 3.6f * scale);
    // Sparse celestial guide marks around the seal.
    g.setColour(theme::outline.withAlpha(0.42f));
    g.drawLine(sealCentre.x - sealRadius * 1.85f, sealCentre.y,
           sealCentre.x - sealRadius * 1.18f, sealCentre.y,
           1.0f * scale);
    g.drawLine(sealCentre.x + sealRadius * 1.18f, sealCentre.y,
           sealCentre.x + sealRadius * 1.85f, sealCentre.y,
           1.0f * scale);

    g.setColour(theme::boneDim.withAlpha(0.48f));
    const float starRadius = 1.2f * scale;
    g.fillEllipse(sealCentre.x - sealRadius * 1.55f - starRadius,
              sealCentre.y - starRadius,
              starRadius * 2.0f, starRadius * 2.0f);
    g.fillEllipse(sealCentre.x + sealRadius * 1.55f - starRadius,
              sealCentre.y - starRadius,
              starRadius * 2.0f, starRadius * 2.0f);

    // section panels
    for (const auto& s : sections)
{
    const juce::Graphics::ScopedSaveState state(g);
    g.setOpacity(s.enabled ? 1.0f : 0.34f);

    auto b = s.bounds;

    juce::ColourGradient stone(
        theme::panel.brighter(0.08f).withAlpha(0.84f),
        (float) b.getX(),
        (float) b.getY(),
        theme::iron.darker(0.12f).withAlpha(0.92f),
        (float) b.getX(),
        (float) b.getBottom(),
        false);

    g.setGradientFill(stone);
    g.fillRect(b);

    g.setColour(theme::outline.withAlpha(0.72f));
    g.drawRect(b, 1);

    g.setColour(theme::boneDim.withAlpha(0.08f));
    g.drawRect(b.reduced(sc(2)), 1);

    g.setColour(theme::outline.withAlpha(0.28f));
    g.drawHorizontalLine(
        b.getY() + 1,
        (float) b.getX() + sc(2),
        (float) b.getRight() - sc(2));

    g.setFont(lnf.getBodyFont(15.0f * scale));
    g.setColour(theme::bone.withAlpha(0.76f));
    g.drawText(
        s.title,
        b.getX() + sc(8),
        b.getY() + 2,
        b.getWidth() - sc(16),
        sc(16),
        juce::Justification::centredLeft);

    g.setColour(theme::bloodBright.withAlpha(0.60f));
    g.fillRect(
        (float) b.getX() + 8.0f * scale,
        (float) b.getY() + 18.0f * scale,
        24.0f * scale,
        1.5f);
}

    // outer frame and corner brackets
    g.setColour(theme::outline);
    g.drawRect(getLocalBounds(), 2);
    g.setColour(theme::bloodBright.withAlpha(0.60f));
    const float m = 6.0f, len = 16.0f, t = 2.0f;
    g.fillRect(m, m, len, t);                   g.fillRect(m, m, t, len);
    g.fillRect(w - m - len, m, len, t);         g.fillRect(w - m - t, m, t, len);
    g.fillRect(m, h - m - t, len, t);           g.fillRect(m, h - m - len, t, len);
    g.fillRect(w - m - len, h - m - t, len, t); g.fillRect(w - m - t, h - m - len, t, len);
}

void GaldrAudioProcessorEditor::drawRidge(juce::Graphics& g, float baseY, float amplitude,
                                          int seedStep, juce::Colour colour) const
{
    static const float peaks[] = { 0.55f, 0.95f, 0.30f, 0.75f, 0.15f, 0.85f,
                                   0.45f, 0.65f, 0.25f, 0.90f, 0.40f };
    constexpr int numPoints = 16;
    const auto w = (float) getWidth();
    const auto h = (float) getHeight();

    juce::Path ridge;
    ridge.startNewSubPath(0.0f, h);
    for (int i = 0; i < numPoints; ++i)
    {
        auto xPos = w * (float) i / (float) (numPoints - 1);
        auto peak = peaks[(i * seedStep) % 11];
        ridge.lineTo(xPos, h * baseY - h * amplitude * peak);
    }
    ridge.lineTo(w, h);
    ridge.closeSubPath();

    g.setColour(colour);
    g.fillPath(ridge);
}
