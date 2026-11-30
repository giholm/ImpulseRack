# RackPlugin — Dual IR Loader + 5-Slot VST Host

A JUCE 7 audio plugin (VST3 / AU) that looks like a hardware rack unit:

* **Dual IR loader**: IR A and IR B each have LOAD IR, GAIN (-24…+12 dB), MIX (0–100 %), BYPASS and an LED. Both use `juce::dsp::Convolution`.
* **5-slot plugin host**: each slot has LOAD (a menu of scanned plugins, plus a rescan option), BYPASS with an LED, EDIT (opens the plugin's editor in a floating window) and ✕ (remove).
* **Full state recall**: IR file paths, knob settings, bypass flags, and every hosted plugin's description plus its base64 state are saved in the host session as ValueTree XML.

## Prerequisites

| | |
|---|---|
| JUCE | 7.x (tested target: 7.0.12) — `git clone --branch 7.0.12 https://github.com/juce-framework/JUCE.git` |
| CMake | 3.22 or newer |
| macOS | Xcode 13+ (AU + VST3) |
| Windows | Visual Studio 2019/2022 with "Desktop development with C++" (VST3) |
| Linux | build-essential plus `libasound2-dev libfreetype6-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libfontconfig1-dev` (VST3) |

The VST3 SDK comes bundled with JUCE, so you don't need to download it separately.

### How CMake finds JUCE
It checks these locations in order: `-DJUCE_DIR=/path/to/JUCE`, then `../JUCE`, then `~/JUCE`, then `find_package(JUCE)`. If none of them work, you can pass `-DRACKPLUGIN_FETCH_JUCE=ON` to download JUCE 7.0.12 automatically. If JUCE still isn't found, configuration stops and prints instructions.

## Building

**macOS**
```bash
cmake -B build -G Xcode -DJUCE_DIR=~/JUCE
cmake --build build --config Release
# Output: build/RackPlugin_artefacts/Release/VST3/RackPlugin.vst3 and AU/RackPlugin.component
```

**Windows (Developer PowerShell)**
```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64 -DJUCE_DIR=C:/dev/JUCE
cmake --build build --config Release
# Output: build\RackPlugin_artefacts\Release\VST3\RackPlugin.vst3
```

To have the build copy the plugin into the system plugin folders automatically, add `-DRACKPLUGIN_COPY_AFTER_BUILD=ON`. Otherwise, copy the `.vst3` into `~/Library/Audio/Plug-Ins/VST3` (macOS) or `C:\Program Files\Common Files\VST3` (Windows) yourself.

## Using the plugin

1. Put **RackPlugin** on a stereo track.
2. **IR section**: click **LOAD IR** and choose a `.wav`, `.aif` or `.flac` file, then set GAIN and MIX. Double-click a knob to reset it. **BYPASS** removes that IR from the blend; the LED is lit when the slot is active and has an IR loaded.
3. **Plugin chain**: click **LOAD**, then **Rescan plugins** the first time. Scanning runs in the background and the results are cached in `<user app data>/MyStudio/RackPlugin/KnownPlugins.xml`. After that, pick a plugin from the manufacturer sub-menus. **EDIT** opens the plugin's GUI, or a generic editor if it has none. **✕** removes the plugin.
4. Save your DAW project. On reload, the IRs and all hosted plugins come back with the same settings.

## Architecture

```
input ─► VSTHostSection  slot1 ─► slot2 ─► slot3 ─► slot4 ─► slot5 ─► IRSection (A ⊕ B) ─► output
```

| File | Role |
|---|---|
| `PluginProcessor` | Owns `IRSection` and `VSTHostSection`. Runs the chain and then the IR blend. Saves and restores state. Reports latency to the host as IR latency plus the sum of the active plugins' latencies, and re-checks it with a 2 Hz timer. |
| `IRSection` | Two `dsp::Convolution` engines. IR files load on JUCE's internal background thread. Per slot: `out = (dry·(1-mix) + wet·mix)·gain`. When both slots are active, their outputs are summed and averaged so the level stays at unity; when both are bypassed, the dry signal passes through. Gain, mix and bypass changes are smoothed. |
| `VSTHostSection` | `AudioPluginFormatManager` (VST3, plus AU on macOS), `KnownPluginList`, and 5 `AudioPluginInstance` slots processed in series. The audio thread uses a try-lock, so swapping a plugin never blocks audio. New plugins are prepared and have their state restored before they're swapped in. Scanning uses `PluginDirectoryScanner` on a background thread. |
| `RackLookAndFeel` | Dark rack styling: brushed-metal knobs with an amber indicator, bevelled buttons, panels with corner screws, monospace fonts, and the `RackLed` component. |
| `IRSlotComponent` / `PluginSlotComponent` | The per-slot UI. A plugin slot closes its editor window before the hosted plugin is unloaded or replaced. |
| `PluginEditor` | 800×700 window: header, IR panel, and the plugin-chain panel inside a `Viewport`. |

### Notes and limitations
* The chain is a direct serial chain with no `AudioProcessorGraph`. A bypassed slot is skipped entirely, and its latency is removed from the reported total.
* Plugins are created synchronously on the message thread. That's fine for VST3 and AUv2, but formats that need async creation (AUv3) will show an error.
* The IR and slot controls are internal state, not host-automatable parameters.
