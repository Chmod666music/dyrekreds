# Dyrekreds

[![Build](https://github.com/Chmod666music/dyrekreds/actions/workflows/build.yml/badge.svg?branch=dyrekreds)](https://github.com/Chmod666music/dyrekreds/actions/workflows/build.yml)

**Dyrekreds** is a free and open-source synthesizer plugin maintained by
**Fuimadane**. It is derived from
[Galdr](https://github.com/andreademurtas/galdr), originally created by
Andrea De Murtas.

Dyrekreds is currently available as VST3, CLAP, AU on macOS, and a standalone
application. Development began on 21 August 2026.

## Project status

Dyrekreds 1.0.0 is the first stable release. Automated Linux, Windows and macOS validation is complemented by manual Bitwig Windows tests of CLAP and VST3: samples, settings and independent editor sizes survive project reopen.

macOS targets Intel 10.15+ and Apple Silicon 11+. A real Mac DAW retest of this release is not available. The upstream CLAP state-reproducibility validator case remains excluded; manual CLAP recall passed. Further compatibility reports are welcome.

## Features

- 12-voice engine with poly, mono and legato modes
- Two band-limited oscillators with unison, detune and stereo spread
- FM, hard sync, sub oscillator and white or pink noise
- Morphing wavetable mode with 32 mip-mapped frames
- Multimode filter with drive, envelope and keytracking
- Eight-slot modulation matrix and a third envelope
- Tempo-synchronised arpeggiator, LFOs, tremolo and delay
- MPE-friendly pitch bend and pressure
- Scala `.scl` microtuning
- WAV, AIFF and MP3 sample import with pitch-tracked playback
- Sample browser remembers the last folder used
- Pitch-aware sample time stretching with independent Speed and Pitch controls (-24 to +24 semitones)
- Smooth, Transient and Percussive stretch modes
- Draggable Sample Start/End controls
- Granular and freeze modes with five grain-motion patterns
- Interactive sample waveform with realtime playhead, scrubbing, zoom up to 64x, panning and scrolling
- Improved Sample Start, Sample End and Granular Position controls
- Project restoration of loaded samples and interface size; VST3 remembers its resized window
- Distortion, bitcrusher, ring modulation, chorus, delay and reverb
- Granular “Blizzard” texture layer
- Preset browser with 27 factory presets inherited from Galdr
- MIDI learn, undo and redo
- Sample waveform, spectrum analyser and on-screen keyboard
- Resizable dark-fantasy interface

## Downloads and testing

Download 1.0.0 for Linux, Windows and macOS:

https://github.com/Chmod666music/dyrekreds/releases/tag/v1.0.0

Packages: `Dyrekreds-v1.0.0-Linux.tar.gz`,
`Dyrekreds-v1.0.0-Windows.zip` and
`Dyrekreds-v1.0.0-macOS.tar.gz`. The macOS package contains signed and
notarised VST3, CLAP, AU and standalone builds. These packages do not include
demo MP3 files; sample import still supports MP3.

Testing feedback is also welcome on the Dyrekreds Discord:

https://discord.gg/Pfvkux2bG

## Building

Requirements:

- Git
- CMake 3.22 or newer
- A C++20 compiler
- JUCE’s platform-specific build dependencies

To build the exact 1.0.0 release, clone its tag and submodules:

```sh
git clone --branch v1.0.0 --recurse-submodules https://github.com/Chmod666music/dyrekreds.git
cd dyrekreds
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```

On Linux, install the JUCE dependencies listed in
`.github/workflows/build.yml` before configuring the build.

Build artifacts are written to `build/Dyrekreds_artefacts/Release/`:

| Artifact | Install location |
|---|---|
| `VST3/Dyrekreds.vst3` | Windows: `C:\Program Files\Common Files\VST3` · macOS: `~/Library/Audio/Plug-Ins/VST3` · Linux: `~/.vst3` |
| `CLAP/Dyrekreds.clap` | Windows: `C:\Program Files\Common Files\CLAP` · macOS: `~/Library/Audio/Plug-Ins/CLAP` · Linux: `~/.clap` |
| `AU/Dyrekreds.component` | macOS only: `~/Library/Audio/Plug-Ins/Components` |
| `Standalone/Dyrekreds` | Run directly without plugin installation |

## Testing

Configure and build the project, then run the test executable.

On Linux:

```sh
xvfb-run --auto-servernum ./build/DyrekredsTests_artefacts/Release/DyrekredsTests
```

## Origin and attribution

Dyrekreds is based on Galdr:

- Original author: Andrea De Murtas
- Original project: https://github.com/andreademurtas/galdr
- Dyrekreds modifications and maintenance: Jon Skarin / Fuimadane
- Dyrekreds development began: 21 August 2026

The original copyright notices, project history and third-party attributions are
preserved. See `NOTICE.txt` for details.

## License

The Galdr-derived source code and Dyrekreds modifications are distributed under
the **GNU General Public License, version 3 or later**. See
[LICENSE](LICENSE).

The project also includes third-party components under their respective
licenses:

- JUCE framework — GNU Affero General Public License v3
- VST3 SDK interfaces — MIT License
- CLAP and clap-juce-extensions — MIT License
- UnifrakturMaguntia and IM Fell English fonts — SIL Open Font License 1.1

Binary distributions must include the applicable license texts, `NOTICE.txt`
and access to the complete corresponding source code for the exact released
version.

*VST is a registered trademark of Steinberg Media Technologies GmbH.*
