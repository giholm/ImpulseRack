# ImpulseRack — Dual IR Loader + 5-Slot VST Host

A JUCE 8 audio plugin (VST3 / AU) that looks like a hardware rack unit:

* **Dual IR loader (first in the chain)**: IR A and IR B each have LOAD IR, GAIN (-24...+12 dB), BYPASS and an LED. Both IRs are 100 % wet (`juce::dsp::Convolution`). A shared **BLEND** knob crossfades between them (A ... B, default 50/50).
* **Phase tools against comb filtering**: each IR has a **Ø PHASE** button (polarity invert, with LED). **ALIGN** (under the BLEND knob, on by default) time-aligns the two IRs by cross-correlation and auto-flips IR B's polarity when it is inverted relative to IR A.
* **5-slot plugin host**: a **PLUGIN LIBRARY** toolbar where you choose which VST3 folder(s) are scanned (never the whole system), and each slot has LOAD (a menu of scanned plugins, plus *Select VST3 folder...* and a *Plugin library* sub-menu), BYPASS with an LED, EDIT (opens the plugin's editor in a floating window) and ✕ (remove).
* **Full state recall**: IR file paths, knob settings, bypass flags, and every hosted plugin's description plus its base64 state are saved in the host session as ValueTree XML.

## Prerequisites

| | |
|---|---|
| JUCE | 8.x (tested target: 8.0.15) — `git clone --branch 8.0.15 https://github.com/juce-framework/JUCE.git` |
| CMake | 3.22 or newer |
| macOS | Xcode 13+ (AU + VST3) |
| Windows | Visual Studio 2019/2022 with "Desktop development with C++" (VST3) |
| Linux | build-essential plus `libasound2-dev libfreetype6-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libfontconfig1-dev` (VST3) |

The VST3 SDK comes bundled with JUCE, so you don't need to download it separately.

### How CMake finds JUCE
It checks these locations in order: `-DJUCE_DIR=/path/to/JUCE`, then `../JUCE`, then `~/JUCE`, then `find_package(JUCE)`. If none of them work, you can pass `-DIMPULSERACK_FETCH_JUCE=ON` to download JUCE 8.0.15 automatically. If JUCE still isn't found, configuration stops and prints instructions.

## Building

**macOS**
```bash
cmake -B build -G Xcode -DJUCE_DIR=~/JUCE
cmake --build build --config Release
# Output: build/ImpulseRack_artefacts/Release/VST3/ImpulseRack.vst3 and AU/ImpulseRack.component
```

**Windows (Developer PowerShell)**
```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64 -DJUCE_DIR=C:/dev/JUCE
cmake --build build --config Release
# Output: build\ImpulseRack_artefacts\Release\VST3\ImpulseRack.vst3
```

To have the build copy the plugin into the system plugin folders automatically, add `-DIMPULSERACK_COPY_AFTER_BUILD=ON`. Otherwise, copy the `.vst3` into `~/Library/Audio/Plug-Ins/VST3` (macOS) or `C:\Program Files\Common Files\VST3` (Windows) yourself.

## Using the plugin

1. Put **ImpulseRack** on a stereo track.
2. **IR section**: click **LOAD IR** and choose a `.wav`, `.aif` or `.flac` file, then set each IR's GAIN and the shared **BLEND** (0 = only IR A, 1 = only IR B). Double-click a knob to reset it. **BYPASS** removes that IR: if only one IR is active it plays at full level and BLEND is ignored, and if neither is active the dry input passes through. The LED is lit when the slot is active and has an IR loaded.
3. **Comb filtering when blending?** Two IRs recorded with different mics or mic positions arrive at slightly different times and/or with opposite polarity, so mixing them cancels some frequencies. Leave **ALIGN** on (the button under the BLEND knob): when both IRs are loaded, the plugin cross-correlates the first 30 ms after each IR's onset, finds the time offset (searched within ±10 ms) and delays the earlier IR by that many samples, so no IR content is lost. If the best match is negative it also inverts IR B. The status below the button shows the result, e.g. `ALIGNED: B +0.42 ms / POLARITY FLIPPED` (the delayed IR and the offset). Each IR's **Ø PHASE** button inverts its polarity manually, on top of ALIGN; its LED shows the effective polarity, including an automatic flip. Polarity changes ramp over 50 ms, so they don't click. Turn ALIGN off to use the raw files. ALIGN, PHASE and everything else are saved with the session.
4. **Plugin chain**: the first time, click **SELECT VST3 FOLDER** at the top of the plugin-chain panel (or *Select VST3 folder...* in any slot's LOAD menu) and pick your VST3 folder (it opens at `~/Library/Audio/Plug-Ins/VST3` by default). Only that folder is scanned, and only when you ask: nothing is scanned when the plugin loads. The status bar shows the folder and a *SCANNING n/N: name* progress line. **PLUGIN LIBRARY** lets you add another folder, rescan, clear the folders, clear the plugin list, or (macOS) optionally scan Audio Units, which is system-wide. If the DAW crashes while a scan is running, the plugin that was being scanned is recorded and skipped from then on (shown as *N plugin(s) skipped*); *Clear plugin list and skipped plugins* resets this. Folders are saved in `ScanFolders.xml` and results in `KnownPlugins.xml`, both under `<user app data>/MyStudio/ImpulseRack/` (on first run, settings from older builds in `MyStudio/RackPlugin/` are copied over automatically). After the scan, pick a plugin from the manufacturer sub-menus. **EDIT** opens the plugin's GUI, or a generic editor if it has none. **✕** removes the plugin.
5. Save your DAW project. On reload, the IRs and all hosted plugins come back with the same settings.

## Architecture

```
input ─► IRSection [IR A] + [IR B] (equal-power BLEND) ─► VSTHostSection  slot1 ─► slot2 ─► slot3 ─► slot4 ─► slot5 ─► output
```

| File | Role |
|---|---|
| `PluginProcessor` | Owns `IRSection` and `VSTHostSection`. Runs the IR section first, then feeds its output through the plugin chain. Saves and restores state. Reports latency to the host as IR latency plus the sum of the active plugins' latencies (the chain is serial, so order doesn't change the total), and re-checks it with a 2 Hz timer. |
| `IRSection` | Two `dsp::Convolution` engines. IR files load on JUCE's internal background thread. Each IR is fully wet and scaled by its gain. With both active: `out = A·gain_A·cos(blend·π/2) + B·gain_B·sin(blend·π/2)` (equal-power crossfade). With only one active (the other bypassed or not loaded), that IR is output at full level and blend is ignored. With neither active, the dry input passes through. Gain, blend, bypass and polarity changes are smoothed. All IR (re)loading runs on one background job thread. With ALIGN on and both IRs loaded, that job reads both files, runs `IRAlign::findAlignment` (direct cross-correlation, onset + 30 ms window, ±10 ms lag) and loads both IRs as buffers with the earlier one zero-padded. Common leading silence is trimmed, so no latency is added; the reported latency is still the convolution engines' (0). `blend`, `align` and per-slot `phaseFlip` are saved in state; the per-slot `mix` property from older sessions is ignored. |
| `VSTHostSection` | `AudioPluginFormatManager` (VST3, plus AU on macOS), `KnownPluginList`, and 5 `AudioPluginInstance` slots processed in series. The audio thread uses a try-lock, so swapping a plugin never blocks audio. New plugins are prepared and have their state restored before they're swapped in. Scanning uses `PluginDirectoryScanner` with a dead-man's-pedal file. It runs one plugin per timer tick on the message thread (many plugins crash if they're created on a background thread), covers only the user-chosen folders, and skips ImpulseRack itself (and older builds named RackPlugin). |
| `RackLookAndFeel` | Dark rack styling: brushed-metal knobs with an amber indicator, bevelled buttons, panels with corner screws, monospace fonts, and the `RackLed` component. |
| `IRSlotComponent` / `PluginSlotComponent` | The per-slot UI. A plugin slot closes its editor window before the hosted plugin is unloaded or replaced. |
| `IRAlign.h` | Header-only, JUCE-free onset detection and cross-correlation (lag + polarity). |
| `PluginEditor` | 800×770 window: header, IR panel (IR A │ BLEND knob with A/B end labels, ALIGN toggle + status │ IR B), and the plugin-chain panel inside a `Viewport`. |

### Notes and limitations
* The chain is a direct serial chain with no `AudioProcessorGraph`. A bypassed slot is skipped entirely, and its latency is removed from the reported total.
* Plugins are created synchronously on the message thread. That's fine for VST3 and AUv2, but formats that need async creation (AUv3) will show an error.
* The IR and slot controls are internal state, not host-automatable parameters.

## Continuous integration

The CI workflow lives at `ci/build.yml` (see *Enabling CI* below). Once copied to `.github/workflows/build.yml` it runs on every push to `main`, on pull requests, and on demand:

| Runner | Builds | Validation |
|---|---|---|
| macOS 14 | VST3 + AU (universal arm64/x86_64, Xcode) | pluginval (strictness 5) on the VST3, `auval` on the AU |
| Windows 2022 | VST3 (Visual Studio 2022, x64) | pluginval (strictness 5) on the VST3 |

JUCE 8.0.15 is fetched automatically (`-DIMPULSERACK_FETCH_JUCE=ON`). The built plugins are uploaded as workflow artefacts.

### Enabling CI

GitHub Apps cannot push workflow files, so the workflow is stored at `ci/build.yml`. To activate it, either:

- **Web:** on GitHub click *Add file → Create new file*, name it `.github/workflows/build.yml`, paste the contents of `ci/build.yml`, and commit to `main`; or
- **Locally:** `mkdir -p .github/workflows && git mv ci/build.yml .github/workflows/build.yml && git commit -m "Enable CI" && git push`

## Testing the macOS build from CI

**Easiest:** paste this into Terminal. It downloads, installs and un-quarantines both plugins in one go:

```bash
curl -fsSL https://raw.githubusercontent.com/giholm/ImpulseRack/main/scripts/install-mac.sh | bash
```

Manual steps:

1. Download the zip from the **Releases** page (e.g. `ImpulseRack-macOS-v0.4.0.zip`) and double-click it to get the `dist` folder. (CI artefacts on the Actions page are wrapped in a second zip and need to be unzipped twice; if Archive Utility refuses a file, use `ditto -x -k file.zip ~/Desktop` in Terminal.)
2. Copy the plugins into place:
   ```bash
   cp -R dist/*.vst3      ~/Library/Audio/Plug-Ins/VST3/
   cp -R dist/*.component ~/Library/Audio/Plug-Ins/Components/
   ```
3. The plugins are ad-hoc signed, not notarized, so remove the download quarantine flag or macOS will block them:
   ```bash
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/*.vst3 ~/Library/Audio/Plug-Ins/Components/*.component
   ```
4. Restart your DAW and rescan (Logic: *Settings → Plug-in Manager → Reset & Rescan*). It appears as **MyStudio → ImpulseRack**.

> **Note on the name:** the plugin was renamed from *RackPlugin* to **ImpulseRack**. Test builds up to v0.3.0 still install as `RackPlugin.vst3` / `RackPlugin.component` and show up as *MyStudio → RackPlugin*. The plugin ID (`Myst` / `RKPL`) has not changed, so existing DAW sessions keep loading after the update. The installer removes old `RackPlugin` bundles from your user plug-in folders so you don't end up with duplicates. The legacy CMake options `-DRACKPLUGIN_FETCH_JUCE` / `-DRACKPLUGIN_COPY_AFTER_BUILD` still work as aliases.

## ImpulseRack Lite

**ImpulseRack Lite** is the IR loader on its own, without the plugin host. It has the same IR A / IR B slots (LOAD, BYPASS, GAIN, Ø PHASE), and the shared equal-power **BLEND** knob in a smaller window, with its own GARIAN Digital Audio look (see below). It never scans or loads other plugins, so use it if you only need IR loading or if the full version's plugin scan causes trouble in your DAW.

* Its own plugin ID (`aufx IRLt Myst`) and bundle names (`ImpulseRack Lite.vst3` / `ImpulseRack Lite.component`), so it installs **alongside** the full ImpulseRack without conflicts. Neither installer removes the other version.
* **Auto-align, always on:** Lite has no ALIGN button. Whenever both IRs are loaded (with LOAD IR, drag-and-drop, or a reopened session), they are time- and polarity-aligned automatically, using the same algorithm as the full version's ALIGN. The result appears under the BLEND knob, e.g. `ALIGNED: A +0.77 ms / POLARITY FLIPPED`. Alignment is always calculated from the original IR files, so a reopened session ends up exactly as aligned as when you loaded the IRs, never shifted twice. Older Lite sessions saved with ALIGN off now open aligned. Ø PHASE still works on top of it.
* IR paths, gains, bypass, phase, blend and all EQ and compressor settings are saved with your DAW session. Reported latency is the IR section's latency (the EQ and compressor add none).
* **GARIAN Digital Audio GUI** (since v0.10.0): the Lite window (800 × 842 since v0.11.0) follows the GARIAN brand guide. It has:
  * a title bar with the GARIAN horizontal logo (dark variant, taken from the brand guide) and the **IMPULSE RACK** wordmark, set like the GARIAN wordmark in Michroma Tape Cream with a Valve Glow descriptor line and a small LITE tag;
  * a Studio Black body with flat panels;
  * G-Dial knobs: a near-black body with a Patina tick ring and a Tape Cream pointer. The red Valve Glow pointer appears only on **DRIVE**, the "character" control;
  * IBM Plex Mono labels and values;
  * flat slide switches for SHELF/BELL, HI-Q/NORM, EQ OUT/IN, METER GR/OUT and COMP OUT/IN;
  * a cream VU meter face, the only warm, light surface;
  * red lamps used only for active indicators;
  * a footer with the ACTIVE lamp and the version.

  The logo and the OFL fonts (Michroma, IBM Plex Mono, DM Serif Display) are embedded via JUCE BinaryData. The source files and licence texts are in `assets/`. The full ImpulseRack keeps its rack look.
* Built from the same sources with `IMPULSERACK_LITE=1` (CMake target `ImpulseRackLite`). CI uploads it as the `ImpulseRackLite-macOS` artifact.

### Lite: 1081-style console EQ

The Lite version has a 4-band console EQ panel directly below the IR loader. The signal flow is **IR A/B → EQ → compressor → output**. The panel is custom-painted in the GARIAN style. It keeps the 1081-style layout and stepped selectors, and the selected step is highlighted in Tape Cream. The full ImpulseRack does **not** include the EQ.

| Section | Controls |
|---|---|
| HPF / LPF | 18 dB/oct stepped selectors: HPF OFF/27/47/82/150/270 Hz, LPF OFF/3.9k/5.6k/8.2k/12k/18k |
| LF | Stepped freq 33/56/100/180/330 Hz, gain ±18 dB, SHELF/BELL |
| LMF | Stepped freq 220–1200 Hz (10 steps), gain ±18 dB, HI-Q |
| HMF | Stepped freq 1.5–8.2 kHz (10 steps), gain ±18 dB, HI-Q |
| HF | Stepped freq 3.3/4.7/6.8/10/15 kHz, gain ±18 dB, SHELF/BELL |
| Output | TRIM ±24 dB, DRIVE 0–24 dB for the always-on analog saturation stage, master EQ IN/OUT (red lamp = EQ in) |

* All four bands are always active, and the analog stage is always on (set its amount with DRIVE). The analog stage is treble-compensated, so with all bands at 0 dB the response stays flat (within 0.02 dB up to 16 kHz at 48 kHz). Only the added harmonics are anti-alias filtered. Use the master EQ IN/OUT to compare.
* Every control is an automatable host parameter (IDs `eq_*`). Changes are smoothed inside the DSP, so there is no zipper noise. Double-click a knob to reset it.
* Zero latency (matched biquads, no oversampling). Realtime-safe: no allocation or locks on the audio thread.
* EQ settings are saved with the session. Sessions saved before the EQ existed load with the EQ flat (all defaults). Sessions from v0.6.0-test load normally: their old band IN/OUT and ANALOG settings are ignored.
* The DSP is the vendored `ConsoleEq4` engine in `Source/consoleeq/`. A quick offline check is in `tests/eq_test.cpp`: `g++ -std=c++17 -O2 tests/eq_test.cpp -o eq_test && ./eq_test`.

### Lite: LA-3A-style opto compressor

Since v0.11.0, the Lite version has an optical compressor panel below the EQ, modelled on the LA-3A behaviour (it is not a circuit clone). It is laid out like the LA-3A front panel: **GAIN** on the left, the **VU meter** in the centre and **PEAK REDUCTION** on the right. There is a METER switch to the left of the VU and a COMP OUT/IN switch to its right; the red lamp means the compressor is in. It has no Mix, HF Emphasis or Comp/Limit controls. The full ImpulseRack does **not** include the compressor.

| Control | Parameter ID | Range | Default |
|---|---|---|---|
| GAIN (output makeup) | `comp_gain` | −12 … +24 dB | 0 dB |
| PEAK REDUCTION (amount) | `comp_peak` | 0 … 10 | 0 (no compression) |
| COMP OUT/IN (bypass) | `comp_bypass` | IN / OUT | IN |
| METER (VU mode) | `comp_meter` | Gain Reduction / Output | Gain Reduction |

* **Optical behaviour:** a stereo-linked detector drives a T4-style cell model.
  * Attack is about 1.5 ms.
  * Release has two stages. A fast stage gives back about 50 % within roughly 60–85 ms. A slow, program-dependent "memory" tail then takes about 0.8–3 s; it is longer after long or heavy compression and shorter after brief peaks.
  * The knee is soft (12 dB). The ratio rises with level from about 3:1 to 4:1.
  * PEAK REDUCTION scales the sidechain drive, like the hardware knob.
* **VU meter:** a needle meter with VU ballistics (about 300 ms).
  * In GR mode the needle rests at 0 and falls with gain reduction, like the LA-3A.
  * In OUTPUT mode, 0 VU = −18 dBFS RMS.
  * Meter values reach the GUI through lock-free atomics.
* **Click-free bypass:** COMP OUT is a 10 ms crossfade. Once settled, the audio passes through untouched (bit-transparent). GAIN and PEAK REDUCTION changes are smoothed (about 20 ms), so there is no zipper noise.
* **Zero latency;** realtime-safe. All time constants are derived from the sample rate.
* **Defaults and older sessions:** the defaults are neutral (PEAK REDUCTION 0, GAIN 0 dB, COMP IN). The compressor is then bit-transparent, so sessions saved before v0.11.0 sound exactly as before. Their missing compressor parameters load at these defaults. A new instance also leaves the sound unchanged until you turn PEAK REDUCTION up.
* The DSP is `Source/optocomp/OptoCompressor.h`. A quick offline check is in `tests/comp_test.cpp`: `g++ -std=c++17 -O2 tests/comp_test.cpp -o comp_test && ./comp_test`.

Install on macOS:

```bash
curl -fsSL https://raw.githubusercontent.com/giholm/ImpulseRack/main/scripts/install-lite-mac.sh | bash
```

Then restart your DAW and rescan. It appears as **MyStudio → ImpulseRack Lite**.
