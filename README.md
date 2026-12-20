# Chaos Pedals

A guitar pedal board plugin (Audio Unit for Logic Pro, plus VST3 and Standalone) with six pedals in a chain you can reorder:

**Gate, Octaver, Overdrive, Fuzz, Chaos, Preamp** (default order)

![Editor](docs/ui_fuzz_bigboy.png)

Each pedal has its own ON / BYPASS switch. Drag the tiles in the chain strip to change the order they run in. The order is saved
with your Logic session. Click a tile to edit that pedal. Input and Output gain, with level meters, sit in the header.
Every knob is an automatable parameter in Logic. Double-click a knob to type a value.

## The pedals

### Gate
A simple noise gate. **Threshold** (where it opens), **Release**, and **Range** (how far it closes, down to -80 dB).
Put it first in the chain to quieten a high-gain pedal, or last to tidy up Chaos.

### Octaver
Analog-style monophonic octaver. Play single notes, ideally on the neck pickup.

| Knob | What it does |
| --- | --- |
| Dry | Level of your unprocessed signal |
| -1 Oct / -2 Oct | One / two octaves down |
| +1 Oct | One octave up (rectifier style, fuzzy) |
| **Fizz** | 0 = smooth, rounded analog-style sub. 100 % = ring-modulator buzz (the first version's synthy sound) |
| **Grit** | Soft saturation on the octaves: harmonics and a little squash |
| Tone | Low-pass on the generated octaves |
| Track | Pitch-tracking filter. Lower it for steadier tracking on low strings, raise it for high notes |

Why the first version sounded like a synth: it multiplied the signal with the divided square wave, which makes a loud perfect fifth
sit on top of the octave. It now uses a square at half the frequency following the string's volume, like a real analog octaver.

**Matched to a recording (v3).** The defaults were fitted to two clips of a real octaver run from the same DI: one octave down only,
smooth, band-limited (it peaks around 125 Hz and falls about 20 dB per octave above 300 Hz, with nothing useful below ~80 Hz) and it
follows your playing level. The octave comes out about as loud as the dry signal at 50 % mix; here that is Dry 75 % and -1 Oct 55 %.

### Overdrive (Tube Screamer style)
The diodes only clip the *added* signal; your clean signal always passes underneath. Runs 4x oversampled.

| Knob | What it does |
| --- | --- |
| Drive / Tone / Level | The three classic controls |
| **Mix** | Blend of the dry input and the processed signal |
| Low Cut | High-pass before the clipper. Higher = tighter low end |
| Hump | Where the mid hump sits (720 Hz is the classic) |
| **Hump Level** | How loud the clipped mid hump is against the clean signal underneath, -12 to +12 dB |
| Mid Gain / Mid Freq | Extra boost or cut before the clipper, at a frequency you pick |
| High Cut | Low-pass before the clipper. Lower = less fizz |

### Fuzz
A style menu with four fuzzes, each with Level, Tone and Distortion plus the controls of the pedal it is based on.
These are models built from recordings, reviews and published control lists, not circuit-exact copies. Swollen Pickle, HM-2 and
Big Boy were fitted to recordings of real units (see "How the models were matched" below).

| Style | Based on | Specific controls |
| --- | --- | --- |
| **Swollen Pickle** | Way Huge Swollen Pickle MkII (a Big Muff style fuzz) | **Crunch** (how compressed and squashed the fuzz is), **Scoop** (0 = flat, default; 1 = a -10 dB scoop centred on 400 Hz) |
| **Cathedral** | Spline Laboratories Cathedral | **Glare** (octave-up that gates the signal more as you turn it up), **Blend** (dry in), and a 3-way **Voice**: Upper Mid fuzz, Glare OD, Lower Mid fuzz. Tone acts as its Shape control |
| **HM-2** | Boss HM-2 "Swedish chainsaw" | **Low** (up to +/-7 dB around 80 Hz) and **High** (up to +/-5.4 dB around 1.08 kHz), its Color Mix controls, and a **Custom** switch like the HM-2W (more gain, more fundamental kept, fuller lows and defined highs). The Tone knob is hidden because Low and High are its tone |
| **Big Boy** | A big, bass-heavy fuzz, modelled on a reference recording | **Bass** (the weight of the low end, the big hump around 55 Hz) and **Squash** (0.5 as recorded; higher = the fuzz sags and compresses as you play harder, lower = it follows your dynamics) |

Output levels are matched across the styles, so switching between them stays in the same loudness range. On HM-2 and Big Boy the
Level knob only adds about +4 dB between noon and fully up, like the recordings did. Use the Output knob for more.

### Preamp
Four voicings plus Drive, Tone, Level and a **Mix** knob. Each mode was fitted to a recording of a real preamp, played from the
same DI, so the gain, compression and clipping match it. Runs 4x oversampled.

| Mode | Character | Gain at low level |
| --- | --- | --- |
| **1 Clean** | Transparent. Only the very top of a hard pick rounds off | +1.8 dB |
| **2 Warm** | A little compression and even harmonics | +5.4 dB |
| **3 Crunch** | Obvious compression and edge on hard picking | +8.7 dB |
| **4 Cranked** | Heavy asymmetric clipping with plenty of top | +15.9 dB |

Drive moves the gain +/-12 dB around the recorded gain of the mode (harder clipping as you raise it), Tone tilts low against high,
Level is -24 .. +12 dB, and Mix blends the preamp with your untouched signal. The mode names are mine: rename them in `Parameters.h`.

### Chaos (inspired by Tallon Electric's The Noise)
The first version was a noise and glitch box, which sounded like white noise and not like The Noise. The Noise is actually a destructive
up-octave pitch shifter, so Chaos is now built around one.

| Knob | What it does |
| --- | --- |
| **+1 OCT / +2 OCT** | Latching switches that shift your signal up one or two octaves. +2 wins if both are on. Automate them in Logic to play it like the real pedal's footswitches |
| **Rise** | How long the shift takes to glide in (and back out), from instant to a slow swell of 1.5 s |
| **Panic** | Adds a second voice detuned up to a tritone, so it beats and turns dissonant |
| **Chaos** | Random pitch wandering of up to about 3 semitones, plus random modulation of the other effects |
| **Speed** | All-pass feedback and amplitude modulation. Past noon it turns into ring-mod style roughness |
| Intensity | Master amount of destruction. Noon = knobs at face value, past noon everything is pushed harder |
| Stability | High = slow and regular, low = fast and erratic (glitch timing and pitch movement) |
| Crush | Bit depth and sample-rate reduction |
| Glitch | Random stutters, repeats, reverse and half or double speed loops |
| Noise | Static that follows your playing: it is silent when you are silent, coloured and crackly rather than white hiss |
| Mix | Dry / wet |

Panic, Chaos and Speed are my reading of the reference pedal, based on reviews. Tell me what feels wrong and I'll adjust.
The pitch shifter works best on single notes (it tracks the note's period). With chords it falls back to a rougher shift.
When a shift is engaged it adds about 16 ms of delay, which is part of its sound. With +1 / +2 off, Chaos is exactly transparent
when its knobs are at zero.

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

Reported latency is a few samples (from the oversampling), so Logic compensates automatically.

## Building without Xcode (GitHub Actions)

`.github/workflows/build-mac.yml` builds the AU and VST3 on a GitHub-hosted Mac. Push this folder to a GitHub repository,
open the **Actions** tab, run **Build macOS plugin**, and download the `Chaos-Pedals-macOS` artifact when it finishes.
Unzip `Chaos-Pedals-AU.zip`, then in Terminal:

```bash
xattr -dr com.apple.quarantine "Chaos Pedals.component"
cp -R "Chaos Pedals.component" ~/Library/Audio/Plug-Ins/Components/
```

Then restart Logic. The build is ad-hoc signed, not notarised, which is fine for testing on your own Mac.

## How the models were matched

Swollen Pickle, HM-2, Big Boy, the Octaver and the four Preamp modes were fitted to recordings of real units, all played from one raw
guitar DI. The fit is done in code: the DI is run through the plugin's DSP and compared with the recording (tone curve in 1/6-octave
bands, crest factor, how much the output level follows the input level, and sample-by-sample error where it makes sense).

| Model | What was matched | Result on the recording's DI |
| --- | --- | --- |
| Swollen Pickle | tone shape, dynamics, and the Scoop control (a clean -10 dB / Q 0.76 bell at 400 Hz) | tone within ~3 dB, level within 0.2 dB (also with Scoop at max). Crest factor 10 dB against 14 dB: mine is a little squarer |
| HM-2 (noon / High up / all max) | tone, crest, level, the High bell (+5.4 dB at 1.08 kHz) and Low bell (+7 dB at 80 Hz) | tone within 0.6 dB, level within 0.1 dB |
| Big Boy | tone (with a +17 dB bump at 55 Hz), crest, level | tone within 1.5 dB, level within 0.2 dB |
| Octaver | tone of the octave, level relationship, one octave down only | tone within ~3 dB |
| Preamp 1-4 | small-signal gain, compression curve, asymmetry, harmonic content | tone within 1.2 dB, level within 0.5 dB |

Not matched, because there is no recording of it: **Cathedral** (still built from its published control list), the Tube Screamer
and Chaos. Knob settings of the recordings were assumed (noon for the Pickle and Big Boy, max for the HM-2 "at max"), so a mismatch
in the knob ranges is possible, in particular the cut side of the HM-2 Low and High, which only the boost side was recorded for.

## Tests

The DSP is plain C++ with no JUCE dependency (`Source/dsp/`), so it can be tested on its own:

```bash
cmake -B build -DCHAOS_BUILD_TESTS=ON
cmake --build build --target dsp_test fuzz_gate_test chaos_test preamp_test processor_test editor_snapshot
./build/dsp_test && ./build/fuzz_gate_test && ./build/chaos_test && ./build/preamp_test && ./build/processor_test
```

`processor_test` loads the real plugin and runs every pedal across channel layouts, block sizes, sample rates and random pedal orders.
`editor_snapshot` renders the UI of every pedal to PNG files in `docs/`.

## Project layout

```
Source/dsp/Octaver.h        octaver
Source/dsp/Tubescreamer.h   overdrive with pre-EQ
Source/dsp/Fuzz.h           four fuzz styles
Source/dsp/Preamp.h         four-mode preamp
Source/dsp/NoiseGate.h      gate
Source/dsp/Chaos.h          pitch shifter, glitch, crush, noise, instability
Source/dsp/Common.h         filters, RNG, helpers
Source/Modules.h            the six pedals and the chain order
Source/Parameters.h         every parameter (IDs, ranges, defaults)
Source/PluginProcessor.*    audio processing, oversampling, chain, state
Source/PluginEditor.*       the UI, with Source/ui/ holding its parts
CMakeLists.txt              build
tests/                      DSP, processor and UI snapshot tests
```

## Tweaking the sound

- Ranges and defaults for every knob: `Source/Parameters.h`
- How the Chaos knobs map to behaviour: `Chaos.h`
- Overdrive character (clip voltage, gain range, tone range): `Tubescreamer.h`
- Fuzz voicings (frequencies, gains, clipping curves): `Fuzz.h`
