# SD-Voice

[日本語](README.md) | [English](README.en.md)

A 64-bit VST3 effect plugin that makes manually assembled vocals for otoMAD / YTPMV (singing voice cut into single notes and spliced together) and dialogue-matching tracks easier to hear. Its purpose is to tame sibilance and resonance peaks, make breaths and plosives less prominent, and even out level differences between segments. The specification is based on the SD-Voice specification v2 (`SD-Voice-spec-v2.md`).

- **Format**: VST3 (64-bit)
- **Supported OS**: Windows 10 / Windows 11 (x64)
- **Framework**: JUCE 8.0.6 (C++20)
- **Version**: 0.2.1 (released 2026-12-24)
- **License**: AGPLv3 (see LICENSE). JUCE 8 is available under AGPLv3 or a commercial license; v0.2.1 is distributed under AGPLv3. Switching to a commercial license remains a future consideration (see "License").

## Features

The signal chain has the following 8 stages. Segment level equalization (RMS leveler), the A/B slots, and the editor are also implemented.

1. Input gain and mono cleanup
2. Plosive suppression
3. Breath adjustment
4. De-esser
5. Dynamic resonance suppression
6. Presence
7. Segment level equalization
8. Output gain and mix

45 parameters (the 31 spec v2 parameters plus 14 extensions: `Deesser Mode`, `Deesser Listen`, `Resonance Sharpness`, `Resonance Delta`, and the 10 Resonance Advanced parameters) and 7 factory presets are active. Use the A/B slots at the top (`A` / `B` and `Copy`) to compare two settings (`Deesser Lookahead`, `Deesser Delta`, `Deesser Listen`, and `Resonance Delta` are preserved across switches and presets).

- **Mono Low**
  - Only the Side component below `Mono Low Freq` (`40–200 Hz`, default `120 Hz`) is removed with a Linkwitz-Riley 4th-order (two cascaded 2nd-order highpasses). The Mid path is untouched, so a mono source keeps its level and tone. The default is Off, and Off is a bit-exact bypass. The (L+R)/2 summing method is not used.
- **Plosive suppression**
  - A plosive segment is detected by a combined gate: a low-frequency (20–120 Hz) energy rise, the LF−MF energy ratio (threshold 12 dB), and the LF crest factor (threshold 8 dB). Only the detected segment has its low band lowered temporarily using a dynamic double-precision RBJ low-shelf (120 Hz). The cap is set by `Plosive Amount` (`0–100%`, default `30%`, 100% gives at most 12 dB), and a 2.5 kHz component is unaffected. The reduction band edge is 120 Hz; whether 150 Hz is better is decided by ear (spec v2, section 5.5). The thresholds are provisional and tuned by ear.
- **Breath adjustment**
  - A breath segment is detected by four conditions: non-voiced (energy in 150–1000 Hz more than 10 dB below broadband), high-frequency (4 kHz and above) energy ratio 0.5 or more, relative level (12 dB or more below the voiced peak), and a gentle rise (fast vs slow broadband RMS ratio between −3 and +5 dB). It is lowered by broadband gain by at most −12 dB (never silenced). Attenuation starts after the detection conditions hold for 45 ms (shortened from 50 ms by the 2026-12-22 audit fix; 45 ms is provisional until confirmed by listening). The breath gain is applied after the de-esser lookahead delay line, so with lookahead the untreated interval shortens by the lookahead (Off: 45 ms, 3 ms: 42 ms, 5 ms: 40 ms). 500 ms of continuous detection returns the gain automatically. The Whisper preset defaults Breath Off.
- **De-esser (Japanese sibilants, 3–12 kHz)**
  - It tames the sibilants of Japanese syllables (sa, shi, su, se, so, sha, shu, sho, chi, tsu). The target band is `3–12 kHz`, and the detection center frequency is adjusted with `Deesser Freq` (`3.0–12.0 kHz`, default `6.5 kHz`).
  - Detection uses the relative ratio of high-frequency RMS to broadband RMS (HF−BB), not the absolute level. Because the ratio does not change with the input level, detection sensitivity stays consistent for material mixing whispers and shouts. Detection stops when broadband RMS is below `-60 dBFS`, so hiss in the silence floor does not trigger it by mistake.
  - Reduction uses a dynamic RBJ peaking EQ. The limit per sibilant is set by `Deesser Max Reduction` (`0.0–12.0 dB`, default `6.0 dB`), and the release is set by `Deesser Release` (`20–200 ms`, default `80 ms`).
- **Delta monitoring**
  - When `Deesser Delta` is On, the plugin outputs only the removed component (input minus processed output), so you can check that only sibilants are removed. When `Deesser` is Off, Delta is disabled and the dry signal is output. Preset switching does not overwrite it.
- **Discrete lookahead**
  - `Deesser Lookahead` is a discrete choice of `Off` / `3 ms` / `5 ms` and cannot be automated. The default is `Off` (0 samples of latency). Latency only increases by the lookahead amount (at most 5 ms) when lookahead is used. Delay sample counts use integer arithmetic (at 44.1 kHz, 3 ms = 132 samples and 5 ms = 220 samples; at 48 kHz, 144 / 240 samples; at 96 kHz, 288 / 480 samples; at 192 kHz, 576 / 960 samples). Preset switching does not overwrite it.
- **Dynamic resonance suppression (5 internal bands: 350 Hz / 800 Hz / 1.8 kHz / 4 kHz / about 11 kHz. Controls are the Low / Mid / High groups)**
  - Each band is detected by the relative ratio of band RMS to broadband RMS, and a prominent band is lowered only then, with serial dynamic RBJ peaking EQs. Detection runs on the de-esser output to avoid processing sibilance twice. The threshold is `Resonance Threshold` (`-30.0–0.0 dB`, default `-12.0 dB`), each band's cap is `Resonance Max Reduction × Amount / 100` (`Max Reduction` `0.0–12.0 dB`, default `8.0 dB`), and the release is `Resonance Release` (`30–400 ms`, default `150 ms`). Detection stops below `-60 dBFS` broadband RMS. The band above 9 kHz uses peaking by default. The center frequencies and Q=1.0 are provisional and will be tuned by ear.
  - Band reduction is verified by tests (each band reaches `-8.0 dB` at its center for a prominent input). A flat input gives `0 dB` GR.
- **Deesser Mode Shelf**
  - When `Deesser Mode` is `Shelf`, the de-esser reduction uses a high-shelf characteristic. Peak (dynamic RBJ peaking) lowers only around the detection center frequency, while Shelf lowers the whole band above the center frequency. `Deesser Freq` is used both as the detection center and the shelf corner.
- **Deesser Listen**
  - When `Deesser Listen` is On, the output is the detection high-pass filter output directly, so you can hear what the de-esser detects. When `Deesser` is Off, Listen is disabled and the dry signal is output. It is excluded from preset switching, A/B switching, and Custom detection.
- **Resonance Delta**
  - When `Resonance Delta` is On, the output is only the resonance component removed by the resonance suppression, so you can check that only resonance is removed. When `Resonance` is Off, it is disabled and the dry signal is output. It is excluded from preset switching, A/B switching, and Custom detection.
- **Resonance Advanced**
  - The `Resonance Advanced…` button in the OUTPUT section opens a panel for the 10 parameters: per-band center frequency shift (`Freq Shift`, -12 to +12 semitones) and threshold trim (`Threshold Trim`, -12 to +12 dB) for the 5 bands. The panel also shows each band's actual center frequency and the mapping between the 3 groups (Low / Mid / High) and the bands.
- **How the 3 resonance groups map to the 5 bands**
  - The 3 Amount knobs correspond to the Low (350 Hz / 800 Hz bands), Mid (1.8 kHz band), and High (4 kHz / 11 kHz bands) groups. For a group with 2 bands, the smaller (min) of the two amounts is applied. The sidebar RES meters show each of the 5 bands' GR.
- **Resonance Sharpness**
  - `Resonance Sharpness` (`1.0–4.0 Q`, default `1.0 Q`) is the Q of the resonance suppression detection and reduction filters. Raising Q narrows the bands and reduces overlap with neighbouring bands.
- **Presence (peaking EQ)**
  - A static peaking EQ that makes the voice easier to hear. The center frequency is `Presence Freq` (`2.0–5.0 kHz`, default `3.5 kHz`) and the gain is `Presence Gain` (`-6.0–+6.0 dB`, default `+2.0 dB`, Q=1.2). At +4.0 dB the leakage is +0.81 dB at 7 kHz and +0.15 dB at 12 kHz, within the specification limits (7 kHz < +1.5 dB, 12 kHz < +0.5 dB).
- **Segment level equalization (RMS leveler)**
  - Measures the stereo-linked RMS ((L²+R²)/2) after the presence stage and slowly corrects the gain toward a long-term target RMS. The correction is limited by `Leveler Max Correction` (`0.0–6.0 dB`, default `4.0 dB`) and never exceeds ±6 dB. `Leveler Mode` is Vocal (400 ms RMS window, 350 ms attack, 1.5 s release) or Fast (120 ms, 75 ms, 375 ms). Below `Leveler Spill` (`-60.0–-18.0 dBFS`, default `-42.0 dBFS`) the target update stops and the previous gain is held, so the level does not jump up after a pause. At the first active window the target is initialized to that window's RMS and the correction starts at 0 dB. The attack/release times and the target time constant (10x the window) are provisional values to be tuned by ear.
- **A/B slots**
  - The `A` / `B` buttons at the top switch between two setting snapshots, and `Copy` duplicates the current setting into the other slot. The slots are held by the processor, survive closing the editor, and are included in the saved state (state format schemaVersion 2; older states still load). `Deesser Lookahead`, `Deesser Delta`, `Deesser Listen`, and `Resonance Delta` do not change on an A/B switch. Preset switching does not rewrite the slots.
- **Time-domain processing only**
  - All processing is done in the time domain; no FFT is used. The latency target is 0 samples (only the de-esser lookahead adds at most 5 ms).

## Glossary

- **De-esser**: A process that detects sibilants (the high-frequency noise in sounds such as "s" and "sh") and temporarily lowers only that band.
- **Sibilance**: The consonant component in sounds such as "sa", "shi", and "su" that carries strong energy above 3 kHz.
- **Delta monitoring**: A function that outputs only the component removed by processing, so you can check that only the intended component was removed.
- **Lookahead**: A method that detects a signal before processing it, by delaying the signal for a short time. It catches the attack of a sibilant without missing it, at the cost of added latency.
- **Dynamic resonance suppression**: A process that lowers only a prominent resonance in several bands limited to the vocal range, and only when it exceeds a threshold. It is not a static EQ cut.
- **RMS leveler**: A process that measures the input RMS level and slowly corrects the gain toward a target level, evening out level differences between segments. It is not a compressor.

## Usage

1. Select a base setting from the preset menu at the top (all stage settings are applied; `Deesser Lookahead`, `Deesser Delta`, `Deesser Listen`, and `Resonance Delta` are not overwritten).
2. Adjust the sibilant detection center frequency with `Deesser Freq` and the detection sensitivity with `Deesser Sensitivity`.
3. Limit the maximum reduction per sibilant with `Deesser Max Reduction`.
4. Turn `Deesser Delta` On to listen to only the removed component and check the adjustment.
5. Adjust each band's suppression with `Resonance Low / Mid / High Amount` and the detection threshold with `Resonance Threshold`. Check each band's GR on the sidebar's RES 350 / 800 / 1.8K / 4K / 11K meters.
6. Adjust how easy the voice is to hear with `Presence Freq` and `Presence Gain`.
7. Even out segment level differences with `Leveler Mode` (Vocal / Fast), `Leveler Strength`, `Leveler Max Correction`, and `Leveler Spill`. Check the correction amount on the bipolar meter (-6 to 0 to +6 dB) on the right side of TONE & LEVEL.
8. Switch between two settings with the `A` / `B` buttons and copy the current slot to the other with `Copy`.

### Screen operations

| Operation | Action |
| :--- | :--- |
| Drag | Change a parameter value |
| Mouse wheel | Change a parameter value (one notch changes the value by 0.15 of the range) |
| Double-click | Return a parameter to its default value |
| Numeric entry in the value box below a knob | Keyboard entry of a parameter value |
| `A` / `B` buttons | Switch between two setting snapshots for comparison (no automation notification to the host) |
| Drag the bottom-right corner of the window | Resize while keeping the aspect ratio (`720:560`) (`540×420` to `1440×1120`) |

## Parameters

All parameters support DAW automation and project saving, except `Deesser Lookahead`, which cannot be automated. `Deesser Lookahead`, `Deesser Delta`, `Deesser Listen`, and `Resonance Delta` are not overwritten by preset switching. The 10 Resonance Advanced parameters (36–45) are adjusted in the panel opened by the `Resonance Advanced…` button in the OUTPUT section.

| # | Parameter ID | Display name | Range / choices | Default | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 1 | `input_gain` | Input Gain | `-24.0 – +24.0 dB` | `0.0 dB` | Input gain |
| 2 | `mono_low` | Mono Low | `Off` / `On` | `Off` | Removes the Side component below `Mono Low Freq`|
| 3 | `mono_low_freq` | Mono Low Freq | `40 – 200 Hz` | `120 Hz` | Split frequency of Mono Low|
| 4 | `plosive` | Plosive | `Off` / `On` | `On` | Plosive suppression on/off|
| 5 | `plosive_amount` | Plosive Amount | `0.0 – 100.0 %` | `30.0 %` | Plosive reduction amount|
| 6 | `breath` | Breath | `Off` / `On` | `On` | Breath adjustment on/off|
| 7 | `breath_amount` | Breath Amount | `0.0 – 100.0 %` | `20.0 %` | Breath reduction amount. 100% gives at most -12 dB|
| 8 | `deesser` | Deesser | `Off` / `On` | `On` | De-esser on/off |
| 9 | `deesser_freq` | Deesser Freq | `3.0 – 12.0 kHz` | `6.5 kHz` | Sibilant detection center frequency |
| 10 | `deesser_sensitivity` | Deesser Sensitivity | `0.0 – 100.0 %` | `40.0 %` | Sensitivity of the relative (HF−BB) detection |
| 11 | `deesser_max_reduction` | Deesser Max Reduction | `0.0 – 12.0 dB` | `6.0 dB` | Maximum reduction per sibilant |
| 12 | `deesser_release` | Deesser Release | `20 – 200 ms` | `80 ms` | De-esser release time |
| 13 | `deesser_lookahead` | Deesser Lookahead | `Off` / `3 ms` / `5 ms` | `Off` | Discrete lookahead. Not automatable. Not overwritten by presets |
| 14 | `deesser_mode` | Deesser Mode | `Peak` / `Shelf` | `Peak` | De-esser attenuation character (Peak: dynamic RBJ peaking, Shelf: high shelf) |
| 15 | `deesser_delta` | Deesser Delta | `Off` / `On` | `Off` | Outputs only the removed component for monitoring. Not overwritten by presets |
| 16 | `deesser_listen` | Deesser Listen | `Off` / `On` | `Off` | Listen directly to the detection HPF output. Excluded from presets, A/B and Custom detection |
| 17 | `resonance` | Resonance | `Off` / `On` | `On` | Dynamic resonance suppression on/off |
| 18 | `resonance_low_amount` | Resonance Low Amount | `0.0 – 100.0 %` | `30.0 %` | Suppression amount for the 200–600 Hz band. Center around 350 Hz |
| 19 | `resonance_mid_amount` | Resonance Mid Amount | `0.0 – 100.0 %` | `30.0 %` | Suppression amount for the 1–3 kHz band. Center around 1.8 kHz |
| 20 | `resonance_high_amount` | Resonance High Amount | `0.0 – 100.0 %` | `30.0 %` | Suppression amount for the band above 9 kHz. Center around 11 kHz |
| 21 | `resonance_sharpness` | Resonance Sharpness | `1.0–4.0 Q` | `1.0 Q` | Q of the detection and reduction filters |
| 22 | `resonance_threshold` | Resonance Threshold | `-30.0 – 0.0 dB` | `-12.0 dB` | Relative threshold of each band RMS against broadband RMS |
| 23 | `resonance_max_reduction` | Resonance Max Reduction | `0.0 – 12.0 dB` | `8.0 dB` | Maximum reduction per band |
| 24 | `resonance_release` | Resonance Release | `30 – 400 ms` | `150 ms` | Resonance suppression release time |
| 25 | `resonance_delta` | Resonance Delta | `Off` / `On` | `Off` | Listen to the removed resonance only. Excluded from presets, A/B and Custom detection |
| 26 | `presence` | Presence | `Off` / `On` | `On` | Presence on/off |
| 27 | `presence_freq` | Presence Freq | `2.0 – 5.0 kHz` | `3.5 kHz` | Center frequency of the peaking EQ |
| 28 | `presence_gain` | Presence Gain | `-6.0 – +6.0 dB` | `+2.0 dB` | Gain of the peaking EQ. Q=1.2 |
| 29 | `leveler` | Leveler | `Off` / `On` | `On` | Segment level equalization on/off|
| 30 | `leveler_mode` | Leveler Mode | `Vocal` / `Fast` | `Vocal` | Vocal uses a 400 ms window, Fast uses a 120 ms window|
| 31 | `leveler_strength` | Leveler Strength | `0.0 – 100.0 %` | `30.0 %` | Equalization strength|
| 32 | `leveler_max_correction` | Leveler Max Correction | `0.0 – 6.0 dB` | `4.0 dB` | Correction limit. Never exceeds ±6 dB|
| 33 | `leveler_spill` | Leveler Spill | `-60.0 – -18.0 dBFS` | `-42.0 dBFS` | Activity threshold. Below it, target RMS updates stop and the previous gain is held|
| 34 | `mix` | Mix | `0.0 – 100.0 %` | `100.0 %` | Dry / Wet mix. 0% is the dry signal only |
| 35 | `output_gain` | Output Gain | `-24.0 – +12.0 dB` | `0.0 dB` | Output trim |
| 36 | `resonance_band1_freq_semitones` | Res Band 1 Freq Shift | `-12.0 – +12.0 st` | `0.0 st` | Centre-frequency shift of the 350 Hz band (semitones) |
| 37 | `resonance_band1_threshold_trim` | Res Band 1 Threshold Trim | `-12.0 – +12.0 dB` | `0.0 dB` | Threshold fine adjustment of the 350 Hz band |
| 38 | `resonance_band2_freq_semitones` | Res Band 2 Freq Shift | `-12.0 – +12.0 st` | `0.0 st` | Centre-frequency shift of the 800 Hz band (semitones) |
| 39 | `resonance_band2_threshold_trim` | Res Band 2 Threshold Trim | `-12.0 – +12.0 dB` | `0.0 dB` | Threshold fine adjustment of the 800 Hz band |
| 40 | `resonance_band3_freq_semitones` | Res Band 3 Freq Shift | `-12.0 – +12.0 st` | `0.0 st` | Centre-frequency shift of the 1800 Hz band (semitones) |
| 41 | `resonance_band3_threshold_trim` | Res Band 3 Threshold Trim | `-12.0 – +12.0 dB` | `0.0 dB` | Threshold fine adjustment of the 1800 Hz band |
| 42 | `resonance_band4_freq_semitones` | Res Band 4 Freq Shift | `-12.0 – +12.0 st` | `0.0 st` | Centre-frequency shift of the 4000 Hz band (semitones) |
| 43 | `resonance_band4_threshold_trim` | Res Band 4 Threshold Trim | `-12.0 – +12.0 dB` | `0.0 dB` | Threshold fine adjustment of the 4000 Hz band |
| 44 | `resonance_band5_freq_semitones` | Res Band 5 Freq Shift | `-12.0 – +12.0 st` | `0.0 st` | Centre-frequency shift of the 11000 Hz band (semitones) |
| 45 | `resonance_band5_threshold_trim` | Res Band 5 Threshold Trim | `-12.0 – +12.0 dB` | `0.0 dB` | Threshold fine adjustment of the 11000 Hz band |

## Factory Presets

| # | Preset name | Purpose | Main values |
| :---: | :--- | :---: | :--- |
| 1 | `Default` | Standard for manually assembled vocals. Light cleanup only | Deesser Freq 6.5 kHz, Sensitivity 40%, Max Reduction 6 dB, Release 80 ms, Resonance 30% each, Release 150 ms, Presence Freq 3.5 kHz, Gain +2 dB, Leveler Mode Vocal, Strength 30%, Max Correction 4 dB, Spill -42 dBFS, Breath Amount 20%, Plosive Amount 30% |
| 2 | `Sibilance Strong` | For material with strong sibilants. Tames sibilants firmly | Deesser Freq 6.5 kHz, Sensitivity 70%, Max Reduction 10 dB, Release 70 ms, Resonance High Amount 50%, Low and Mid 30%, Presence Freq 3.5 kHz, Gain +1 dB |
| 3 | `Breath Heavy` | For material with many breaths. Lowers breaths more. Also a starting point for dialogue matching | Breath Amount 60%, Deesser Freq 6.5 kHz, Sensitivity 40%, Release 80 ms, Leveler Mode Vocal, Strength 30%, Presence Freq 3.5 kHz, Gain +2 dB |
| 4 | `Whisper` | For whispered voices. Breath adjustment is Off by default because whispers are close to breaths, and intelligibility is raised | Breath Off (turn On with Amount 10% if needed), Deesser Freq 6.0 kHz, Sensitivity 35%, Resonance Low Amount 20%, Mid 20%, High 30%, Presence Freq 3.5 kHz, Gain +4 dB, Leveler Mode Vocal, Strength 50%, Spill -54 dBFS |
| 5 | `Shout` | For shouted voices. Tames resonance and plosives firmly, and evens out segment level differences more | Resonance 50% each, Threshold -14 dB, Max Reduction 10 dB, Release 120 ms, Plosive Amount 60%, Deesser Freq 7.0 kHz, Sensitivity 60%, Max Reduction 8 dB, Release 70 ms, Presence Freq 3.0 kHz, Gain +1 dB, Leveler Mode Vocal, Strength 60%, Max Correction 6 dB, Spill -36 dBFS |
| 6 | `YTPMV Fast` | For fast YTPMV splices. Faster detection and a stronger leveler so short material does not break down | Deesser Freq 6.5 kHz, Sensitivity 50%, Release 45 ms, Resonance 40% each, Release 80 ms, Leveler Mode Fast (120 ms), Strength 50%, Max Correction 5 dB, Spill -40 dBFS, Plosive Amount 40%, Breath Amount 30% (turn Off if single notes are already cut out) |
| 7 | `Dialogue Clean` | For dialogue matching. Prioritizes word intelligibility without losing the plosive burst as a cue | Leveler Mode Fast, Deesser Freq 5.5 kHz, Sensitivity 40%, Max Reduction 6 dB, Release 80 ms, Plosive Amount 50%, Presence Freq 3.0 kHz, Gain +1.5 dB, Breath Amount 40%, Resonance 30% each, Release 150 ms, Leveler Strength 40%, Max Correction 4 dB, Spill -42 dBFS |

Parameters not listed in the table keep their default values. `Deesser Lookahead`, `Deesser Delta`, `Deesser Listen`, and `Resonance Delta` are not overwritten by preset switching. Preset values are starting points and will be tuned by ear after implementation. All stage values are applied.

## Installation and Build

Install it as follows.

### Installation

#### Installer (recommended)

1. Download `SD-Voice-v0.2.1-win64-setup.exe` from the Releases page on GitHub and run it.
2. The installer places `SD-Voice.vst3` in the following directory.
   ```text
   C:\Program Files\Common Files\VST3\SD-Audio\SD-Voice.vst3
   ```
   If Windows SmartScreen shows a warning, select "More info" and then "Run anyway".
3. Start the DAW and rescan VST3 plugins.

#### ZIP (manual placement)

1. Download `SD-Voice-v0.2.1-win64-vst3.zip` from the Releases page on GitHub.
2. Extract the zip and place the `SD-Voice.vst3` folder in the following directory.
   ```text
   C:\Program Files\Common Files\VST3\SD-Audio\SD-Voice.vst3
   ```
3. Start the DAW and rescan VST3 plugins.

### Build

Requirements: CMake 3.22 or later, Visual Studio 2022 (Desktop development with C++ workload) or another C++20 compiler. JUCE 8.0.6 is fetched by CMake `FetchContent`.

#### Windows (Visual Studio 2022)

```powershell
cmake -B build -A x64
cmake --build build --config Release
```

#### Linux

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

JUCE is fetched over the network by `FetchContent`, so the first build takes a while. To use a local JUCE copy, pass `-DFETCHCONTENT_SOURCE_DIR_JUCE=<path to JUCE>`.

The Linux packages needed to build JUCE are:

```sh
sudo apt-get install -y libasound2-dev libfontconfig1-dev libfreetype6-dev libgl1-mesa-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev libxrender-dev
```

### Tests

```powershell
ctest --test-dir build -C Release --output-on-failure
```

## Notes on Specifications

### Directory Structure

```text
SD-Voice/
├── .github/
│   └── workflows/
│       └── ci.yml           # Linux / Windows build and tests, ASan/UBSan, pluginval, release on tags
├── CHANGELOG.md
├── CMakeLists.txt
├── installer/
│   └── SD-Voice.iss         # Windows installer (Inno Setup)
├── LICENSE                  # AGPLv3
├── README.md                # Japanese
├── README.en.md             # English
├── Source/
│   ├── VoiceEngine.h        # DSP core (all 8 stages)
│   ├── PluginEditor.*       # GUI editor
│   ├── PluginProcessor.*    # Audio processor and APVTS
│   └── ui/
│       └── SDCommonUI.h     # SD series shared UI
└── Tests/
    ├── VoiceEngineTest.cpp
    ├── VoicePerfTest.cpp    # CPU measurement (48 kHz / 512, VM measurement)
    └── ProcessorTest.cpp
```

## Notes

- In v0.2.0, the untreated interval of breath adjustment shortens from 50 ms to 45 ms (42 ms with 3 ms lookahead, 40 ms with 5 ms). The parameter count becomes 45, but the 10 added Advanced parameters default to no change, so existing presets and saved states sound the same. The fonts (Audiowide / Share Tech Mono) and the resonance meters change in appearance.
- This plugin was created with the support of generative AI. Support for environment-specific issues and feature requests may not be available. Pull requests for bug fixes are welcome.
- The author is not responsible for any damage or problems arising from the use of this software.

## License

- **Source code**: [GNU Affero General Public License v3.0](https://www.gnu.org/licenses/agpl-3.0.html) (Copyright (c) 2026 🈂️行, see `LICENSE`)
- **JUCE 8**: under the [JUCE license terms](https://juce.com/legal/juce-8-licence/). JUCE 8 is available under AGPLv3 or a commercial license; v0.2.1 is distributed under AGPLv3.

The current series wording is "own code MIT, VST3 binaries built with JUCE 8 are GPLv3", but AGPLv3 is the accurate term for JUCE 8 binaries. Switching to a commercial license remains a future consideration.
