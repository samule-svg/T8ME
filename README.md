# T8ME by V.O.I.D: time and volume manipulation for FL Studio

| Time | Custom curve | Volume | Perform |
|---|---|---|---|
| ![Time page](docs/previews/t8me_time.png) | ![Custom time curve](docs/previews/t8me_custom.png) | ![Volume page](docs/previews/t8me_volume.png) | ![Perform page](docs/previews/t8me_perform.png) |

*Screenshots of the running plugin, rendered by the plugin tests (`tests/PluginHostTests.cpp`).*

Draw what time and volume do, locked to the song: half speed, reverse, tape stops, scratches, repeats, gates and
sidechain pumping, with pads to play them live. One VST3 (and AU on macOS), built with JUCE 8.
Three pages: **TIME**, **VOLUME** and **PERFORM**.

```
Input -> Time curve or pad -> Volume curve, gate, mute -> Mix -> Output
```

## Quick start

1. Put **T8ME** on any mixer track, or on the Master to bend the whole song.
2. Pick a preset, or click one of the 16 curves on the TIME and VOLUME pages.
3. Press play. The curves follow FL's song position, so the effect lands in the same place every time.
4. To switch live, use the PERFORM page, or automate **Time Curve**, **Volume Curve** and the pads.

## TIME page

The height of the curve is **how far back** the sound is read. The bottom line is NOW. The slope is what you hear:

| Slope | Colour | What you hear |
|---|---|---|
| Flat | red | Normal speed (higher up: normal speed, but late, which is how repeats are made) |
| Rising gently | pale | Slower. Half a beat up per beat is half speed, an octave down |
| Rising 1 beat per beat | grey | Stopped (faded to silence, so it never holds a DC level) |
| Rising 2 beats per beat | blue | Reverse |
| Falling | red | Faster, catching up with NOW. It can never go past NOW: that sound hasn't happened yet |
| A vertical jump | dashed | A cut, cross-faded so it doesn't click |

| Control | What it does |
|---|---|
| **Length** | 1 to 16 beats for one pass of the curve |
| **Amount** | Scales the curve, down to normal playback |
| **Crossfade** | How long a jump takes. Short keeps drums sharp, long is smoother on pads and vocals |

### Your own curve

Click **CUSTOM CURVE** and draw a line across the plot: it plays while you draw. The button switches to a time curve of your own,
apart from the 16, so none of them changes. Click it again, or click one of the 16, to go back; your curve is kept and saved
with the project.

* Drag draws freehand, and going back over a part redraws it. Hold **shift** for a level line (normal speed, however late).
* The slope is the speed, so a shaky hand would sound like a wobbling pitch: the line is smoothed as you draw. A stroke that is
  nearly vertical becomes a clean cut.
* Turn **DRAW** off to move, bend, add and delete the points of the line, on the grid.
* The button is also on the PERFORM page, waits for **Snap**, and can be automated (**Custom Time Curve**).
* Presets play their own time curve, so choosing one switches the button off.

## VOLUME page

The height of the curve is the level. **Length** and **Amount** work as above. **Attack** and **Release** round off the
rising and falling edges: raise them for a softer gate.

## Drawing

* Double-click adds a point, drag moves it, right-click deletes it.
* Drag the small ring in the middle of a line to bend it. Right-click the ring to straighten it.
* **DRAW** paints steps, one grid cell at a time. **Grid** sets the cells (12 and 24 give triplets). Hold shift to leave the grid.
* **Undo** goes back up to 100 changes, **Clear** makes the line flat, **Restore** brings back the slot's factory curve.
* Drawn curves are saved with the project. A dot marks the slots you changed. Presets pick a slot and set the knobs;
  they never overwrite a curve you drew, so a preset that uses a slot you changed plays your version.

## PERFORM page

| Control | What it does |
|---|---|
| **Pads** | Hold to play, right-click (or shift-click) to keep one on. **Tape Stop**, **Reverse**, **Half Speed** and **Stutter** take over from the time curve while held; **Gate** and **Mute** act on the volume. Each is a parameter, so a MIDI pad or an automation clip can press it |
| **Snap** | Off, 1/16, 1 beat or 4 beats: pads and curve changes wait for the next line. A waiting curve blinks |
| **Stop Time** | How long Tape Stop takes to reach a halt |
| **Stutter Size, Gate Size** | 1/4 to 1/64, with triplets |

If several time pads are held, Tape Stop wins over Reverse, then Half Speed, then Stutter.

Details that matter in FL Studio:
* **Constant latency**, 16 samples (0.4 ms at 44.1 kHz), reported to FL for plugin delay compensation. Edges still land on the grid.
* **FL's bypass is routed to the plugin's own bypass**, click-free and time-aligned.
* The first preset is transparent: the output is bit-identical to the input.
* When FL is stopped, the curves keep running on their own clock, so you can try things on live input.
* Starting playback forgets what was played before, so old sound never leaks into a new take or an export.
* The window is resizable, double-clicking a knob resets it, and the page you were on is saved with the project.

## Presets

| Group | Presets |
|---|---|
| Start | Init (transparent) |
| Pump | Sidechain Classic, Sidechain Gentle, Deep Pump, Half-Time Pump, Offbeat Bass, Eighth-Note Pump, Breathing Pad, Triplet Pump |
| Gates | Gate 1/8, Gate 1/16, Gate 1/32, Trance Gate, Soft Trance Gate, Pluck Maker, Tresillo Chop, Slow Tremolo, Triplet Gate 1/8, Triplet Gate 1/16, Fast Trance Gate, Eighth-Note Plucks, Slow Tresillo, Fast Tremolo |
| Speed | Half Speed, Half Speed 2 Bars, Half Speed Blend, Double Time, Tape Stop, Slow Tape Stop, Tape Spin-Up, Down a Semitone, Down a Fourth, Up a Fifth, Stop Every Beat, Quick Spin-Ups |
| Reverse | Reverse 2 Beats, Reverse Every Beat, Reverse Fill, Reverse Swells, Reverse a Bar, Reverse Eighths, Half-Speed Reverse, Reverse Shadow |
| Repeats | Beat Repeat, Repeat the Bar, End Roll, Speeding Roll, Stutter Intro, DJ Scratch, Eighth Repeats, Sixteenth Repeats, Gated Repeat, Fast Scratch |
| Dark trap | Trap Hat Chop, Dark Half-Time, Phonk Drag, Broken Tape, 808 Stop, Hat Rolls 1/32, Slowed and Chopped, Haunted Fourth, Memphis Rewind, Bar-End Choke |
| Transitions | Riser Fade, Drop Out, Outro Slow Down, Glitch Machine, Long Rewind, Vanishing Roll, Fade Up 4 Bars |

The three triplet presets use the **Gate** pad, left on: click it off on the PERFORM page to open the sound.
Down a Semitone, Down a Fourth and Up a Fifth are speed changes, so they also catch up with the song at every jump.

## Download a ready-built plugin

Every push to `main` builds the plugin on GitHub and publishes it on the repository's **Releases** page, with
`T8ME-Windows.zip` and `T8ME-macOS.zip`. The release only goes up if every test below passes.

Windows: unzip, copy `T8ME.vst3` to `C:\Program Files\Common Files\VST3`, then in FL Studio go to
Options > Manage plugins > Find installed plugins. No Visual C++ Redistributable needed.

## Building

**Windows:** you need Visual Studio 2022 or newer (*Desktop development with C++*), CMake 3.22+ and Git.
Double-click `build_windows.bat`, then right-click `install_windows.bat` and choose **Run as administrator**.

**macOS:** `cmake -B build -G Xcode && cmake --build build --config Release --target T8ME_VST3 T8ME_AU`

## Project layout

```
Source/dsp/                  dependency-free engine (header-only, testable without JUCE)
  Curve.h                    points, steps and bends, and the drawing operations (steps and freehand)
  FactoryCurves.h            the 16 time and 16 volume curves, and the empty custom one
  TimeReader.h               24 s of history read at any speed: windowed-sinc interpolation, cross-faded jumps
  TimeVolumeEngine.h         the whole chain, song position, pads, snap, bypass, meters
Source/Parameters.h          parameter IDs / ranges / presets
Source/PluginProcessor.*     JUCE AudioProcessor
Source/PluginEditor.*        the three pages
Source/Widgets.*             the V.O.I.D look, shared with Critical Line
tests/test_engine.cpp        engine checks (no JUCE needed)
tests/PluginHostTests.cpp    whole-plugin and hosted-VST3 checks (JUCE)
```

## Verification

`tests/test_engine.cpp` (662 checks) is built with `-Werror`, and runs under AddressSanitizer and UBSan:
* Transparent settings, both decks off, and bypass are bit-identical to the input at 4 sample rates.
* Half speed, double time and reverse play a tone at the right pitch within 0.05 dB. Reverse is the mirror image of the input.
* Freehand strokes: a shaky straight line plays as one steady pitch, cuts are cuts, the rest of the curve stays, and scribbling never overfills it.
* Repeats land on the beat to the sample. Gates open on the grid.
* A 100 Hz tone through every curve, switch and pad has no steps bigger than its cross-fade allows (no clicks).
* A stopped tape is silent and holds no DC. Snap changes nothing before the grid line.
* Reading between samples is flat within 0.1 dB to 16 kHz. Double speed aliases below -60 dB for an 18 kHz tone.
* Rounded song positions, tempo automation, negative positions and a stopped transport.
* The block size doesn't change the result. Random settings, curves, blocks and tempos stay finite, and NaN input doesn't get stuck.

`tests/PluginHostTests.cpp` runs the real plugin the way a DAW does: every parameter's text, every sample rate from
22.05 to 192 kHz with blocks from 1 to 8192, latency and bypass, automation while curves are edited, all 70 presets
(each different, none more than 1 dB over its input, the named intervals in tune), save and recall, drawing with the mouse, the custom curve from button to sound, every page at three sizes,
and then the built `T8ME.vst3` loaded through JUCE's VST3 host, following the host's song position.

## Known limits

* The history is 24 seconds, so a 16-beat curve can use its full height down to 40 BPM.
* Holding Reverse for more than 12 seconds, Half Speed for more than 48 or Stutter for more than 24 reaches the end of the
  history (sooner if the time curve was already reading back).
* Curves count quarter-note beats from the start of the song. In 3/4, set Snap and Length with that in mind.
* Stereo in and out only.
