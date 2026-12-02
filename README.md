# NeuralChain (v0.2.1)

A Windows host for VST3 plugins (built with Neural DSP in mind) that lets you chain them and control every parameter from one window. Built with JUCE 8.

## What works in this version

- **Plugin discovery**: scans `C:\Program Files\Common Files\VST3`, `C:\Program Files (x86)\Common Files\VST3`, `%LOCALAPPDATA%\Programs\Common\VST3`, `%VST3_PATH%` and folders saved in settings. Background thread with progress bar; crashing plugins are blacklisted (dead-man's-pedal file) and logged; results cached in `%APPDATA%\NeuralChain\plugin-cache.xml`; only changed files are rescanned. Shift+click **Rescan** clears the cache and rescans everything.
- **Browser**: name / vendor / category / format, filter by category and text.
- **Serial chain**: Input → slots → Master. Add (double-click a plugin), remove, drag to reorder, bypass, duplicate, per-slot in/out gain, CPU, latency and output meter. Missing or unloadable plugins stay as placeholders (state preserved on re-save). Licence/authorisation errors are shown in the slot row.
- **Parameter panel**: all parameters of the selected plugin, grouped by VST3 parameter groups or name prefix, searchable, values shown as text with units; **Plugin GUI** opens the plugin's own editor (also via double-click on a slot).
- **Save/load** `.nchain` (XML: plugin descriptions, states, bypass, gains, input/master settings), autosave every 30 s and on exit, restored at launch.
- **Audio**: device selector (ASIO first on first run, WASAPI fallback), mono-input selection for guitar, input/master meters with clip indicator, mute button, status bar (device, rate, buffer, round-trip latency, CPU, xruns, warnings).
- Dark/light theme, window layout remembered, settings in `%APPDATA%\NeuralChain\settings.xml`, rotating logs in `%APPDATA%\NeuralChain\logs`.

## New in 0.2

- **Neural DSP only scan** (default; checkbox in the plugin browser). Other vendors' plugins are never loaded when their vendor can be told in advance (path, or `moduleinfo.json`); otherwise they are loaded once, remembered in `plugin-ignored.txt` and skipped from then on. Untick the box to list everything.
- **Pedalboard chain**: every slot is a card with power switch, up to 12 knobs (toggles for on/off parameters), IN/OUT gain, CPU/latency and an output meter. Right-click a knob: reset / remove from card. **Knobs** button: tick any parameter of the plugin to show it on the card (choices are saved in the `.nchain`). Drag an empty part of a card onto another to reorder. The full parameter list for the selected slot is below the board.
- **Darker theme** (near-black), light theme still available.
- **Crash reporting** - see below.
- Parameter values are now polled from a timer instead of listening on the audio thread (listeners are called by plugins from the audio thread, and posting UI messages from there is a likely source of dropouts).

## 0.2.1: plugin scanning is out-of-process

Every plugin file is now loaded by a separate copy of the exe (`NeuralChain.exe --scan-plugin <file> <result.xml>`, on its own main thread) instead of on a background thread inside the app. A plugin that crashes, calls `abort()` or hangs (90 s timeout) while loading only kills that worker; the file is blacklisted and logged (`Plugin crashed or hung the scanner process - blacklisted: ...`) and the scan continues. Shift+click **Rescan** clears the blacklist. The heartbeat in crash/unclean reports now also says whether a scan was running and which plugin it was on.

## Crash reports

Everything is in `%APPDATA%\NeuralChain\crashes` (button **Crash logs**):

| File | Written when |
|------|--------------|
| `crash_<time>.txt` + `.dmp` | the process dies from an unhandled exception (access violation in a plugin, stack buffer overrun, `std::terminate`, `abort()`). The txt names the faulting module (whose code crashed - NeuralChain or a plugin DLL), the call stack, memory/handle/GDI counts, the last heartbeat (dropouts, CPU, chain contents, per-slot CPU) and loaded modules. |
| `unclean_<time>.txt` | the previous run ended without a clean shutdown and no crash report exists (killed, stack overflow, crash filter replaced). Contains the last heartbeat and the tail of the previous log. |

Also: `logs\neuralchain_*.log` records every dropout burst (`Dropouts: +N (total ...)`) with CPU and memory numbers, so the log shows what happens in the minutes before a crash. On the next start a dialog tells you a crash was detected.
To test that reporting works on your machine: **Ctrl+Alt+Shift+click "Crash logs"** forces a crash.
Send me the newest `crash_*.txt` (and the `.dmp` if possible). The CI artifact now also contains `NeuralChain.pdb`; keep the pdb of the build you are running.

## Build (Windows, Visual Studio 2022, CMake ≥ 3.22)

```
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

JUCE 8.0.4 is fetched automatically. The exe is `build\NeuralChain_artefacts\Release\NeuralChain.exe`.

### ASIO (optional)

The ASIO SDK cannot be redistributed. Download it from Steinberg, then either

```
cmake -B build -DNEURALCHAIN_ASIO_SDK_PATH=C:/SDKs/asiosdk_2.3.3_2019-06-14
```

or set the `ASIO_SDK_DIR` environment variable. The path must contain `common\asio.h`. Without it the app builds with WASAPI/DirectSound only.

## Known limitations

- The Windows-only crash handler (`Source/Settings/CrashHandler.cpp`) could not be compiled where this version was written (Linux, JUCE headers only); the rest was syntax-checked. If the CI build fails, the first error will most likely be there.
- Plugins are hosted **in-process**; a plugin that crashes during playback takes the app down (load/scan crashes are survived). Out-of-process hosting is on the roadmap.
- Chain changes rebuild the graph through JUCE's async render-sequence swap, not a hand-written lock-free swap.
- Not implemented yet: parallel paths, MIDI learn/in/out, automation, pinned "Performance" page, per-plugin preset browser, snapshots, preset library, undo/redo, OSC/WebSocket, tuner, tap tempo/metronome, recording, keyboard shortcuts, fullscreen performance mode.
- Custom plugin folders are read from settings but there is no UI to add them yet.

## Roadmap (in spec order)

1. Parallel paths (split/merge nodes with per-branch level and pan)
2. Keyboard shortcuts, undo/redo (UndoManager), per-slot meters
3. Snapshots and preset library (tags, import/export)
4. MIDI input (program change, CC, MIDI learn) and MIDI output
5. Pinned Performance page, per-plugin preset browser
6. Tuner, tap tempo + host tempo, metronome, WAV recording
7. OSC server, performance mode, high-DPI polish
8. Out-of-process plugin host

## If the app dies and no report is written

Some failures bypass any in-process handler (a plugin calling `__fastfail`/`abort()` from its own runtime). Windows still records them:
Event Viewer -> Windows Logs -> Application -> the "Application Error" entry for `NeuralChain.exe` -> "Faulting module name" and "Exception code". Send me those two lines.
