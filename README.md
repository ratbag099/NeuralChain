# NeuralChain (v0.5)

A Windows host for Neural DSP plugins that splits them into their parts - pre-effect pedals, amp, cab, EQ and
post-effect pedals - so you can mix and match parts from different plugins. Quad Cortex-style grid with a parallel
lane, scenes, stomps and presets on six footswitches (made for the Blackstar Live Logic), and a tuner. Built with
JUCE 8 for a 1200 x 800 touch screen (e.g. 7.4"); the whole UI scales uniformly to any window size or full screen.

## New in 0.5

- **Plugin presets**: PRESETS, FROM PLUGIN PRESETS (or menu, Build from a plugin preset) lists the presets of every
  installed Neural DSP plugin (`C:\ProgramData\Neural DSP\<plugin>`: factory, artist and your own). Tap one:
  NeuralChain builds the chain from it - one block for every pedal that is on, the amp, cab and EQ, with the
  preset's settings, gate, transpose, input / output level and doubler - and saves it to the first empty slot after
  the current preset. CHANGE FOLDER points it elsewhere (e.g. a Bottles / Wine prefix).
- **Doubler**: the plugins' own doubler is now kept on the amp block (switch "Doubler" and "Doubler Spread" in the
  amp's editor). Presets built from plugin presets keep the preset's doubler.
- **Amp / cab / EQ link** (on by default, LINK AMP/CAB/EQ in the editor of an amp, cab or EQ): inside a Neural DSP
  plugin one channel selection drives the amp, the EQ curve and on some plugins the cab voicing. Split into blocks,
  each instance had its own copy, so changing the amp channel did not change the cab or EQ of the same plugin. Linked
  cab / EQ blocks now follow the amp of the same plugin in their row (shown in orange: "Lead · Petrucci X").
- **Adding an amp adds its cab and EQ** (+ MATCHING CAB & EQ in the picker, on by default).
- **Cab selection** now goes through the plugin's host parameter when it has one (a state edit alone could be
  overruled by the parameter - the likely reason cab changes were not heard). Cab changes are logged.
- **Tap the LED** (top right of a block in the grid) to switch it on / off, like in the gear view. Bigger block icons.
- **Stereo**: tap OUT on the grid (or AUDIO) for each input's level and pan - e.g. INPUT 1 left, INPUT 2 right.
- **Confirmations** before deleting a preset or a block, replacing another preset and discarding changes.
- **CPU**: meter in the footer (tap it for the load of every block and the last preset load time). Pedals that are
  switched off go to sleep once their tail has rung out (delay / reverb trails still ring out): no CPU.
- **Faster preset changes**: any instance of a plugin is now reused for any module of that plugin (before: only for
  the same module), and up to 3 instances are kept loaded as spares after a preset change (AUDIO, Spare instances;
  memory only). The block grid shows the load progress. Plugins cannot be created in parallel (VST3 plugins must be
  created on the main thread), so reuse is what makes changes fast.
- **Touch**: bigger menu rows and dialog buttons, swipe to scroll in the gear view, block editor and lists.

## The screen

```
 HEADER   menu  <  BANK 03 · PRESET B / Petrucci Lead  >                GATE / TRANSPOSE
 TOOLBAR  [GRID | GEAR VIEW]            SCENE C · LEAD            [INPUT 1 | INPUT 2] or [+ ADD INPUT 2]
 GRID     IN 1  [comp][drive][amp][cab][eq][delay][reverb][ + ]  OUT 1
          LANE              [ + ] ...       [chorus][octaver]
 FOOTER   [SCENES | STOMPS | PRESETS]  TEMPO  MASTER       PRESETS PLUGINS MIDI AUDIO  [ ]
          [ 1 ] [ 2 ] [ 3 ] [ 4 ] [ 5 hold: tuner ] [ 6 mode ]
```

- **Grid**: tap a block to edit it, tap an empty slot to add one, long-press a block for its menu (on/off, swap,
  move, stomp switch, remove), drag a block onto another slot to move it.
- **Parallel lane**: put blocks in the second row. The signal splits before the first lane block and is mixed back
  after the last one (tap MIX to set both levels). Each row may have its own amp and cab, so dual-amp rigs work.
- **Gear view**: the same chain drawn as flat gear (pedals, amp head, cab, EQ faders) - knobs work there too.
- **Input 2**: + ADD INPUT 2 adds a second, independent chain fed by the interface's second input (second guitar,
  bass, mic ...), mixed into the output. Remove it in the menu.
- Rules per row: one amp, one cab, one EQ (in that order), pre-FX pedals before the amp and post-FX pedals after it,
  one pedal of each type per section. The picker dims what does not fit and says what a choice replaces.
- **Block editor**: every knob big, amp channels (PIEZO / CLEAN / RHYTHM / LEAD), cab and EQ curve selection,
  block in/out level, stomp switch, plugin window, all parameters.
- Long-press a knob: reset, or **MIDI learn** for an expression pedal.

## Scenes, stomps, presets - the footswitches

Six footswitches, the same on screen and on the Live Logic (tap = press and release, hold = 0.6 s):

| Mode | 1 | 2 | 3 | 4 | 5 | 6 |
|------|---|---|---|---|---|---|
| SCENES  | scene A | B | C | D | E (hold: tuner) | next mode |
| STOMPS  | stomp 1 | 2 | 3 | 4 | 5 (hold: tuner) | next mode |
| PRESETS | preset A | B | C | D | bank - (hold: tuner) | bank + (hold: next mode) |

- **Scenes** (A-E per preset) store which blocks are on, the amp channel, cab and - in KNOBS: THIS SCENE mode -
  every knob you turn. Switch to ALL SCENES in the block editor to change a knob everywhere at once. Long-press a
  scene switch on screen to rename it or copy it to another scene.
- **Stomps**: each of switches 1-5 turns a block on/off. New pedals are assigned automatically; change it in the
  block menu or by long-pressing a stomp switch on screen.
- **Presets**: 32 banks of 4 (A-D), stored in `%APPDATA%\NeuralChain\presets`. PRESETS (footer) lists them; tap to
  load, or choose SAVE HERE / DELETE first. Edits are saved when you switch presets (menu: "Save edits when switching
  presets"), Ctrl+S saves. Your 0.3 chain becomes preset 01A on the first start.
- **Tuner**: hold switch 5, press T or use the menu. The output is muted while it is open; any switch closes it.
- **Tempo**: tap TEMPO in the footer, or let the Live Logic's MIDI clock set it - delays and modulation in the
  plugins follow it.

### Blackstar Live Logic setup

1. Connect it by USB - NeuralChain enables it automatically (MIDI drawer shows the inputs and the last message).
2. Rear MODE switch to **CUSTOM**: the six switches send CC 0-5 (factory default), which NeuralChain uses.
3. In the Live Logic editor set the six switches to **Momentary** (ON 127 / OFF 0) so taps and holds can be told
   apart. With Toggle every message counts as a tap and holds are not available (set TOGGLE in the MIDI drawer).
4. **PATCH** mode works too: switches 1-4 send program changes in banks of four and 5 / 6 change the bank - program
   change N loads preset N (bank N/4, preset N%4), the same layout as NeuralChain's library.
5. **EXP 1 / EXP 2**: give them CC numbers in the Live Logic editor (not 0-5), then long-press a knob in NeuralChain,
   choose MIDI learn and move the pedal. Mappings are saved with the preset.
6. Optional: the Live Logic's internal clock and tap switch set the tempo (MIDI drawer: MIDI CLOCK SETS TEMPO).

Keys: 1-6 footswitches, T tuner, left / right previous / next preset, Ctrl+S save, Ctrl+N new, Ctrl+O import,
F11 full screen, Esc close.

## How the splitting works

Neural DSP's "X" plugins (Petrucci X, Nolly X, Plini X, Darkglass Ultimate ...) store their settings as a model with
sections - pre FX, amp, cab, EQ, post FX - each with its own on/off switch, and an on/off switch per pedal.
(This was read from the presets and saved states on your PC.)

Every module in the chain is **its own plugin instance in which everything else is switched off**. That is what
makes Amp (Petrucci X) -> Cab (Plini X) -> EQ (Darkglass Ultimate) possible. Rules:

- one amp, one cab, one EQ (Amp -> Cab -> EQ is always there; a new chain starts with all three from one plugin)
- per pedal section, **one pedal of each type**; "drive" and "overdrive" count as the same type. Picking a second
  delay in POST FX replaces the first. Pre and post sections are separate (a pre delay and a post delay can coexist).
- **one gate** (NeuralChain's own, at the input) - the plugins' own gates and doublers are switched off
- **one transpose** - applied by the first module in the chain only

After a scan NeuralChain *analyses* each Neural DSP plugin once in a separate process (`profiles` folder) to list its
modules. Knob changes go to the plugin as host parameters where the parameter can be matched to the plugin's model;
otherwise they are applied through the plugin's state when the knob is released (the profiles record which way each
control goes, so this can be tuned).

## Why plugins were "skipped because they crashed the scan" (fixed in 0.3)

From your logs and plugin cache:

1. **Archetype Nolly X** was blacklisted by the very first build (0.1). That build scanned plugins on a background
   thread *inside* the app; the app crashed after the scan (the crash was inside another plugin's own thread), and
   the "dead man's pedal" blamed whichever file was being scanned at that moment - Nolly X. The entry was never
   retried, so Nolly X never appeared.
2. **Groove Agent SE / HALion Sonic** (Steinberg) crash when loaded off the main thread inside the app (0.2). Because
   the cache was only saved when a scan finished, each crash lost the previous blacklist entry, so the two took turns
   crashing every start.
3. Since 0.2.1 every plugin is loaded in a separate worker process on its own main thread; Groove Agent SE then
   loaded fine (and was ignored as non-Neural DSP).

0.3 therefore clears the old blacklist once (so Nolly X is scanned again), saves the cache after every plugin, and
records a reason for every skipped plugin (exit code / timeout). **PLUGINS** shows the skipped ones with the reason
and a **RETRY SKIPPED** button.

## Crash reports

Everything is in `%APPDATA%\NeuralChain\crashes` (chain-name menu -> *Crash reports and logs folder*):

| File | Written when |
|------|--------------|
| `crash_<time>.txt` + `.dmp` | the process dies from an unhandled exception. The txt names the faulting module (NeuralChain or a plugin DLL), the call stack, memory/handle counts, the last heartbeat (dropouts, CPU, every module) and loaded modules. |
| `unclean_<time>.txt` | the previous run ended without a clean shutdown and no crash report exists. Contains the last heartbeat and the tail of the previous log. |

`logs\neuralchain_*.log` records dropout bursts, scans, profiles and module loads. Ctrl+Alt+Shift+click the menu
entry forces a crash to test the reporting. If NeuralChain dies with no report: Event Viewer -> Windows Logs ->
Application -> "Application Error" for `NeuralChain.exe` -> faulting module and exception code.

## Build (Windows, Visual Studio 2022, CMake >= 3.22)

```
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

JUCE 8.0.4 is fetched automatically. The exe is `build\NeuralChain_artefacts\Release\NeuralChain.exe` (with
`NeuralChain.pdb` next to it - keep it for reading crash reports). The GitHub workflow in `.github/workflows`
builds the same and uploads both.

ASIO (optional): `cmake -B build -DNEURALCHAIN_ASIO_SDK_PATH=C:/SDKs/asiosdk` (folder containing `common\asio.h`).

## Known limitations

- Only Neural DSP plugins with the "X" state model can be split (all of yours that are installed). Others are listed
  under PLUGINS as "cannot be split".
- One plugin instance per block: a full grid is many instances (more memory than one plugin). When a preset is
  loaded, instances of the same plugin are reused, so preset changes are much faster than the first load - but a
  preset change is not gapless like on hardware.
- Pedal order of presets built from plugin presets follows the usual signal order (comp / wah, drives, modulation,
  delay, reverb); check it against the plugin if it matters.
- Scene changes switch pedals through the plugins' own host parameters (instant). Knobs that have no host parameter
  and the amp channel go through the plugin state, which can cause a short glitch on a scene change.
- The two branches of the lane are not latency-compensated (Neural DSP plugins report little or no latency).
- Controls that cannot be matched to a host parameter are applied on knob release (via the plugin state) and some
  (unknown units) are only editable in the plugin window. The first run writes `profiles\*.xml` - with those the
  matching can be tightened.
- Chains saved by 0.1 / 0.2 (whole-plugin slots) cannot be opened in the module layout.
- In-process hosting: a plugin that crashes during playback still takes the app down (crash report is written).

## Roadmap

1. Tune the parameter matching from the profiles; merge adjacent same-plugin blocks into one instance
2. Gapless preset changes (preload the next preset), spillover of delay / reverb tails between presets
3. Looper, recording, IR loader, out-of-process plugin hosting
