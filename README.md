# Chord Monster

A circuit-bent chord synthesizer for Logic Pro by Eli Lie Labs. One key plays a whole chord in the key you pick, a two-way wheel pushes it brighter or darker, color keys add one extra note, and the playing styles range from human (gospel, bossa, Travis picking) to glitchy (stutter, tape warp, scatter). It also plays as a normal mono or poly keyboard.

Formats: Audio Unit (Logic Pro), VST3 and a standalone app, for macOS 11 or later on Apple Silicon and Intel.

## Get a build

Every push to `main` builds on GitHub's Macs. Open the **Actions** tab, pick the latest run, and download **ChordMonster-macOS** under Artifacts. Tagging a commit `v0.1.0` (or any `v*`) also attaches the zip to a GitHub Release. Install steps are in [INSTALL.txt](INSTALL.txt).

## How it is built

| Part | Where |
| --- | --- |
| Synth voice (saw, pulse with PWM, sub, noise, second saw, 24 dB filter, envelope, glide) | `Source/Synth.h` |
| Chords, wheel voicings, bass + upper voicing, color keys | `Source/Music.h` |
| Playing styles and the step pattern engine | `Source/Styles.h`, `Source/PluginProcessor.cpp` |
| Fuzz, chorus, tremolo, spring reverb | `Source/Effects.h` |
| Parameters (all automatable in Logic, including the chord wheel) | `Source/Params.h` |
| The panel, shown in the plug-in window | `ui/index.html`, `Source/PluginEditor.cpp` |
| Mac build, auval and pluginval checks, packaging | `.github/workflows/build.yml` |

The panel is the same page as the browser prototype. Inside the plug-in it sends knob moves and on-screen key presses to the C++ engine and shows what the engine is playing. All sound comes from the C++ engine, so it works with the window closed and saves with your Logic project.

## Build it yourself (optional)

Needs Xcode and CMake 3.22 or newer.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCM_BUILD_TESTS=ON
cmake --build build --config Release --target ChordMonster_AU ChordMonster_VST3 ChordMonster_Standalone RenderTest
./build/RenderTest_artefacts/Release/RenderTest renders
```

JUCE 9.0.7 is downloaded automatically.

## Licences

- **JUCE** is dual-licensed under AGPLv3 and the commercial JUCE 9 licence. Using it outside AGPLv3 means agreeing to the [JUCE 9 End User Licence Agreement](https://juce.com/legal/juce-9-licence/), and a paid JUCE licence may be required depending on revenue. Read the [licensing FAQ](https://juce.com/get-juce/#licensing-faq) before selling or distributing builds.
- **Fonts** Chivo, Bungee and VT323 are under the SIL Open Font License; their licence files are in `ui/fonts/`.
- Chord Monster's own code has no licence file yet, so all rights are reserved by its author.
