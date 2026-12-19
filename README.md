# Chaos Pedals

A guitar pedal board plugin (Audio Unit for Logic Pro, plus VST3 and Standalone) with three pedals in series:

**Octaver  >  Overdrive  >  Chaos**

![Editor](docs/editor_preview.png)

Each pedal has its own ON / BYPASS footswitch. Input and Output gain sit in the header. Every knob is an automatable
parameter in Logic. Double-click a knob to type a value.

## The pedals

### Octaver
Analog-style monophonic octaver (tracking low-pass, Schmitt trigger and flip-flops, like classic octave pedals).
It is monophonic: play single notes, ideally with the neck pickup. Chords will glitch, and that can be fun.

| Knob | What it does |
| --- | --- |
| Dry | Level of your unprocessed signal |
| -1 Oct / -2 Oct | One / two octaves down |
| +1 Oct | One octave up (rectifier style, fuzzy) |
| Tone | Low-pass on the generated octaves |
| Track | Pitch-tracking filter. Lower it for steadier tracking on low strings, raise it for high notes |

### Overdrive (Tube Screamer style)
Models the classic gain stage: the diodes only clip the *added* signal, while your clean signal always passes underneath.
Runs 4x oversampled to keep aliasing down.

| Knob | What it does |
| --- | --- |
| Drive / Tone / Level | The three classic controls |
| **Pre-EQ** Low Cut | High-pass before the clipper. Higher = tighter low end |
| **Pre-EQ** Hump | Corner of the gain stage's high-pass, i.e. where the mid hump starts (720 Hz is the classic) |
| **Pre-EQ** Mid Gain / Mid Freq | Extra boost or cut before the clipper, at a frequency you pick |
| **Pre-EQ** High Cut | Low-pass before the clipper. Lower = less fizz |

### Chaos (inspired by Tallon Electric's Noise pedal concept)
The experimental heart: glitch, noise, instability and destruction.

| Knob | What it does |
| --- | --- |
| Intensity | Master amount of destruction. Noon = knobs act at face value. Past noon everything is pushed harder and a saturator joins in |
| Chaos | How unpredictable it gets: modulation depth, variety of glitch types, pitch drift, dropouts |
| Stability | High = slow, regular, smooth. Low = fast, jumpy, erratic (events arrive randomly instead of on a steady pulse) |
| Crush | Bit depth and sample-rate reduction |
| Glitch | How often random stutters happen: repeats, reverse, half speed, double speed, tiny buzzy loops |
| Noise | Generated hiss and crackle |
| Mix | Dry / wet |

The randomness comes from logistic-map chaos generators, which drive the crush amount, the noise colour and level,
pitch instability (wow and flutter style) and occasional signal dropouts.
With Intensity, Chaos, Crush, Glitch and Noise all at 0 it is transparent.

## Building on macOS

You need Xcode (from the App Store, run it once to accept the licence) and CMake:

```bash
brew install cmake
```

Then, from this folder:

```bash
cmake -B build -G Xcode
cmake --build build --config Release --target ChaosPedals_AU
```

The first configure downloads JUCE 8 (about a minute). If you already have JUCE, add `-DCHAOS_JUCE_DIR=/path/to/JUCE`.

The build copies the plugin to `~/Library/Audio/Plug-Ins/Components/Chaos Pedals.component` automatically.
For VST3 or the Standalone app, use `--target ChaosPedals_VST3` or `--target ChaosPedals_Standalone`.

### Using it in Logic Pro

1. Quit Logic if it is open, then reopen it. It scans new plugins on launch.
2. Add it on an audio track: an **Audio FX** slot, then **Audio Units > ChaosPedals > Chaos Pedals**.
   Mono and stereo tracks both work. A mono guitar track feeds both channels.
3. If it does not show up: Logic Pro > Settings > Plug-In Manager, select Chaos Pedals, and choose **Reset & Rescan Selection**.
4. If it is listed but fails validation, run this in Terminal and send me the output:
   ```bash
   auval -v aufx Chpd Chps
   ```
5. On Apple Silicon, if macOS or Logic complains about the signature, sign it yourself:
   ```bash
   codesign --force --sign - "$HOME/Library/Audio/Plug-Ins/Components/Chaos Pedals.component"
   ```

Latency is 4 samples (from the oversampling), reported to Logic so it compensates automatically.

## Tests

The DSP is plain C++ with no JUCE dependency (`Source/dsp/`), so it can be tested on its own:

```bash
cmake -B build -DCHAOS_BUILD_TESTS=ON
cmake --build build --target dsp_test processor_test
./build/dsp_test
./build/processor_test
```

`dsp_test` checks, for example, that the octaver produces the right pitches, that more Drive gives more distortion,
that the Hump control tightens the low end, and that Chaos stays finite and bounded at extreme settings.
`processor_test` loads the real plugin and runs it across channel layouts, block sizes and sample rates.

## Project layout

```
Source/dsp/Octaver.h        octaver
Source/dsp/Tubescreamer.h   overdrive with pre-EQ
Source/dsp/Chaos.h          glitch / crush / noise / instability
Source/dsp/Common.h         filters, RNG, helpers
Source/Parameters.h         every parameter (IDs, ranges, defaults)
Source/PluginProcessor.*    audio processing, oversampling, state
Source/PluginEditor.*       the UI
CMakeLists.txt              build
tests/                      DSP and processor tests
```

## Tweaking the sound

Everything is deliberately simple to adjust:

- Ranges and defaults for every knob: `Source/Parameters.h`
- How the Chaos knobs map to behaviour: `Chaos::updateTick()` in `Source/dsp/Chaos.h`
- Overdrive character (clip voltage, gain range, tone range): `Source/dsp/Tubescreamer.h`
