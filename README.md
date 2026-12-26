# NeuralChain (v0.16.0)

A Windows host for Neural DSP plugins that splits them into their parts - pre-effect pedals, amp, cab, EQ and
post-effect pedals - so you can mix and match parts from different plugins, plus built-in NAM capture and IR cab
blocks (which also run natively on Linux / Steam Deck). Quad Cortex-style grid with a parallel lane, scenes, stomps
and presets on six footswitches (made for the Blackstar Live Logic), a tuner, metronome, looper and recorder,
TONE3000 browsing - as a standalone app and as a VST3 plugin for DAWs. Built with JUCE 8 for a
1200 x 800 touch screen (e.g. 7.4"); the whole UI scales uniformly to any window size or full screen.

## Changes since 0.16

- **GET READY** (menu > Setlists): checks every preset of the active setlist (empty slots, plugins that are not
  installed, missing captures / IRs) and loads all the plugins it needs, enough to change between any two of its
  presets. Do it before the show: footswitches wait while a plugin loads, afterwards nothing has to.
- **Warnings you cannot miss**: a red bar over every view, stage view too, when the foot controller or the audio
  device is lost (or another audio device took over). Tap it to hide it.
- **Empty presets are ignored by the footswitches** (and program changes): the sound stays as it is. NEW or PRESETS
  still open an empty slot.
- **No sleep** while NeuralChain runs: the screen stays on. (Steam Deck: see `tools/linux/README-linux.txt`.)
- **Steam Deck: 256-sample buffer** asked for by `run-neuralchain.sh`; `NEURALCHAIN_BUFFER=128` changes it.
- **Fixes: presets and files.** NEW and Import .nchain go to an empty slot instead of the loaded preset's, a deleted
  preset is not brought back by autosave, and empty slots no longer fill up with "New preset". A session import checks
  its backup and every file before it replaces anything (and says so if it was called off), and keeps two different
  IRs with one name apart. A loop that cannot be saved (disk full) gives an error. Accents in preset names stay.
  Changes made in a plugin's own window count as edits also when the window is closed with the
  NeuralChain button, or is still open when you change presets.
  A full disk no longer cuts a preset file short (the old one stays, with a message), and a preset that is moved onto
  another one replaces it only once the move has worked.
- **Fixes: on stage.** Changing presets no longer moves the click's beat 1 or the level of the preset that is still
  playing. A block no longer passes only the dry signal after a delay / reverb was switched off just before a preset
  change. Saving a loop does not interrupt it. NAM / IR blocks do not keep the previous preset's file when
  their own is missing, and the preset change waits (2 s at most) for a NAM capture to load. PREV / NEXT SONG pass over songs without presets. A foot controller that is
  unplugged and plugged in again works without a restart. A knob on an expression pedal ends where the pedal stops,
  the tempo taken from a loop stays when you change presets, and a plugin that sends broken audio is skipped (with a
  message) instead of silencing the chain. The latency display counts lanes and INPUT 2 correctly, and a recording
  ends cleanly if the sample rate changes.
- **Fix: footswitches one to the right after importing a session.** The session carried "footswitch CCs set" but
  not the CCs, so a Live Logic that sends CC 1-6 was pinned to CC 0-5 (switch 1 acted as 2 ...). Sessions now carry
  the six CCs, the flag alone is not imported, and pressing switch 6 once fixes a unit that is still on CC 0-5.
- **Gate and transpose for every preset**: in Gate & transpose, **SAME IN EVERY PRESET** under the gate and under
  transpose keeps that setting when you change presets (switching it on takes the current preset's value). Its value
  is then kept in the settings (and in an exported session), not in the presets. Off: each preset has its own again.
- **Move your whole setup to another computer** (desktop -> Steam Deck): menu > SETUP > **Export session** writes one
  `.ncsession` file with every preset, the setlists, the current chain, your settings and the NAM captures / IRs the
  presets use. Copy it over and use **Import session** there: NeuralChain quits, and at the next start replaces its
  presets, setlists and settings with the session's (the old ones are kept in `NeuralChain/backups`). Captures go to
  the NAM / IR folders ("From session") and the presets point at them. Settings that belong to one computer stay
  (audio device, folders, plugin scan, MIDI inputs, touch mode, TONE3000 sign-in).
- **Presets from another computer find their plugins**: a plugin that is not where the preset says (a Windows path
  on the Steam Deck, which Linux does not even see as a path) is matched by name to the one installed here; if it is
  not installed, its blocks show as not loaded instead of failing again and again.
- **Fix: a new block plays only its own section.** A Neural DSP plugin that has only just started can switch its
  other sections back on (a new reverb block played the whole plugin). A block you add (whether its plugin is loaded
  fresh, taken from a spare or split off a shared instance) and every newly started instance now get their isolation
  applied again 0.5, 1.5 and 4 s later; on a preset change a reused instance is only checked, so nothing reloads mid-song.
- **Setlists: ADD PRESET...** opens all saved presets with a search field over the song's presets: tap one to add it
  (ADD CURRENT still adds the loaded one).
- **Plugin presets: search** above the presets filters the selected plugin's presets by name and folder.
- **Stage view footswitches** use the main view's rule: one line at a fixed size, "..." when too long; the main
  view's label is the same size on every switch.

## New in 0.16

- **Text is never squeezed or shrunk** in the preset name (header), the footswitches and the grid blocks. A long
  preset name scrolls like a ticker (1 s still at each end, then glides to the other end, over and over). Footswitch
  text stays on one line and ends in "..." when too long. A long block or plugin name wraps onto a second line (a
  small block's icon gets smaller to make room).
- **LOOPER switch 1 hold is "TO FILE"** (records the output to a WAV; "END FILE" with the time while it runs), so it no
  longer reads like the tap's REC.
- **Main menu in groups**: PRESET (save / rename / save as / new / revert / A-B, import, chain), PLAY (tuner, stage,
  setlists, tempo, looper, sound) and SETUP (drawers, sound, plugins, app), each group under a caption and a divider,
  with shorter labels.

- **Block editor for touch** (tap a block): a row of big block cards on top (tap = edit that block, its LED = on /
  off), a big ON / OFF footswitch, big knobs five to a page with ‹ › to page (the block's in / out gain are the last
  two), amp channels and cabs as big buttons, and the block's actions in one bar at the bottom.
- **Gear view on one board**: all the gear in signal order on one row you swipe sideways, at touch size - pedals with
  their knobs and a big footswitch, the amp with big channel buttons and all its knobs, the cab with big ‹ › for its
  cabs, the EQ with wide faders. An overview bar above shows every block and the part on screen: tap or drag it to
  jump. Swipe on a card's empty part (knobs and faders turn instead).
- **Shorter plugin names**: "Archetype" is left out wherever a block shows its plugin ("Plini X").

## New in 0.15

- **Footswitch holds are the same in every mode**, on screen and on the controller: hold 3 = click (metronome on /
  off), hold 4 = tuner, hold 5 = previous mode, hold 6 = next mode.
- **New LOOPER layout**: 1 = REC / PLAY / DUB (hold: TO FILE - records the output to a WAV), 2 = STOP (hold: clear), 3 = SAVE LOOP,
  4 = MUTE, 5 = UNDO, 6 = REDO (plus the holds above on 3-6). The looper panel is in the menu (Looper).
- **Scene menu**: tap the scene name in the toolbar to rename / copy the current scene.
- **REMOVE LANE** next to the parallel lane's title: closes an empty lane, or (after asking) removes the lane's blocks.
- Linux: no thin light border round the app; the output meters no longer run past their track above 0 dBFS.

## New in 0.14 - Steam Deck UI

- **Linux is always full screen at the display size** (no fullscreen button; Windows keeps F11): no more stretching / blur in Game Mode.
- **Header**: same big preset name; CLICK, MUTE, master level and CPU on the right. Gate / Transpose are in a drawer (menu).
- **Main menu** is a 3-column in-app panel with switches for the options; Presets / Plugins / MIDI / Audio live there.
- **Grid**: larger block tiles with the LED on the corner, footswitch-number badge next to 1X; the parallel lane is one "+ PARALLEL LANE" bar until used.
- **Footer**: mode tabs are thin colour strips that grow / shrink; a big mode name fades across the screen on every mode change; taller footswitch cards.
- **All pop-ups are inside the app** (rename, tags, setlists, mix, EQ, master ...). Text entry uses the Steam Deck's own keyboard (STEAM + X).
- Bigger text and 56 px controls in the drawers.

## New in 0.13

- **Switch 6 in every mode**: scene F (SCENES), stomp 6 (STOMPS), MUTE / UNMUTE the loop (LOOPER - it keeps
  running in time); hold it to change mode everywhere (the switch shows "HOLD: <next mode>"). Older presets load
  with scene F empty, so it plays the preset as saved until you set it up.
- **Cabs off** (menu: "Cabs off - playing through a real cab"): every cab block - plugin cab, IR Cab, anything with
  the cab role - is off in every preset and scene. Presets are not changed; turning it off brings each preset's cabs
  back. Remembered between launches.
- **Move presets by dragging** (PRESETS, TAP TO LOAD): hold a preset for half a second, then drag it onto another
  slot. If a preset is there, you are asked first (it goes to the recycle bin). The loaded preset, the footswitches
  and setlist songs follow the move.
- **Touch controls always on** (menu, Ctrl+T, or `--touch` at launch): hides the mouse pointer that Steam Input's
  touch-to-mouse leaves on screen. On the Steam Deck, give an action-set button Ctrl+T to switch it. Taps, swipes
  and long presses already work through Steam's touch-to-mouse; GRID / GEAR replaces the two-finger pinch.
- **True black** window background and list wells (#000000) for OLED screens.
- **Gear view**: the plugin's doubler (switch and spread) on the amp face.
- **Add-block screen**: categories in A to Z order.
- **Buffer advisor**: a message when the audio buffer is below 64 samples (the most common cause of dropouts).
- **Faster changes back and forth**: the last four presets played are prepared in the background too.

## New in 0.12

- **Setlists.** A setlist is a list of songs; a song has a name and up to four presets underneath (the parts that
  need a different rig - parts that only change pedals are better as scenes of one preset). New footswitch mode
  SETLIST (after LOOPER): switches 1-4 = the presets of the current song, 5 / 6 = previous / next song (its first
  preset), hold 6 = mode. All presets of the current song are kept loaded in the background, plus the first preset
  of the next and previous song, so changing inside a song never waits for a plugin - with gapless preset changes
  on (AUDIO), the change has no drop-out. The stage view shows "Song 3 of 12 - name". Edit in SETLISTS (menu:
  Setlists, or long-press a switch in SETLIST mode): setlists (new / rename / delete), songs (NEW SONG starts with
  the loaded preset, rename, remove, up / down) and each song's presets (ADD CURRENT PRESET, remove, up / down,
  PLAY). Saved in `setlists.xml` next to the presets folder.
- **Expression pedal setup.** MIDI: tap a "CC > knob" line. Live view of the pedal (the CC it sends and where that
  puts the knob), SET HEEL / SET TOE from where the pedal really stops, the curve (linear, slow start, fast start)
  and the knob range at heel and toe (toe below heel turns it around). REMOVE MAPPING is in there now.
- **Tails per preset.** AUDIO: "This preset's tails" - app setting, cut, or up to 1-10 s. Saved in the preset; a
  preset change uses the setting of the preset you leave.
- **Looper.** LONGEST LOOP: 90 s, 3 min or 5 min (more memory). A sample-rate change no longer loses the loop: it is
  resampled and kept (stopped).
- **Tighter loops.** The loop now starts and ends at the exact sample you pressed (it used to snap to the next audio
  block, up to ~11 ms late at 512 samples). Footswitches with nothing to hold fire when pressed, not when released:
  looper REC / PLAY / DUB, and scene / stomp / preset changes feel quicker too. STOP still waits for the release
  (hold = CLEAR), but closing a first recording with it goes back to when the switch went down. LOOP JOIN: the end
  of the loop crossfades into its start over 4 / 10 (default) / 25 / 50 ms; END TRIM (-40 .. +20 ms) moves where a
  free loop ends, if you tend to hit the switch late or early (bar-locked loops need neither).
- **Latency in the CPU box** (tap CPU in the footer): round-trip latency (interface + blocks) and each block's own.
- **Separate processes restart a crashed plugin by themselves**: the chain is rebuilt (unsaved edits kept) instead
  of the block staying silent - once per plugin in 30 s. No longer marked experimental in the menu.
- **Tuner centred** on wide screens, like the stage view.
- The two branches of a split lane are latency-compensated (the audio graph delays the shorter one); the latency
  readout now counts the longer branch.
- Tempo per preset: already there - the metronome box's SAVE IN PRESET stores the tempo with the preset.
- Build: actions/checkout v5; the workflow adapts the newer Steinberg ASIO SDK to JUCE 8.0.4.

## Fixed in 0.11.1

- **Footswitches one off** (pedal switch 1 worked switch 2 ... switch 5 worked switch 6): the Live Logic sent CC 1-6
  while NeuralChain listened on its factory CC 0-5. The first clean press of switch 6 (CC 6, on / off) now shifts the
  mapping to CC 1-6 and says so; a mapping you set yourself is never changed. New **LEARN SWITCHES** in MIDI: press
  the pedal's switches 1 to 6 in turn and each one's CC is taken.

## New in 0.11

- **Linux / Steam Deck: Windows plugins from Bottles.** Install Neural DSP plugins into a Bottles bottle and
  yabridge into `~/.local/share`; every plugin scan then adds the bottle's VST3 folder to yabridge (`yabridgectl add`
  + `sync`) and scans the Linux copies in `~/.vst3/yabridge`. Each plugin runs with the Wine of its own bottle (a
  small WINELOADER script), so SteamOS needs no system Wine. Scans of Wine plugins get more time (240 s), Windows
  binaries inside a bottle are never loaded directly, and the plugin preset browser reads
  `C:\ProgramData\Neural DSP` from the bottle. PLUGINS shows the bottles, their plugins and the yabridge status.
  Step by step: `tools/linux/README-linux.txt`.
- **Jam to saved loops.** SAVED LOOPS (looper panel: ALL LOOPS / JAM, or the menu: Jam to a saved loop) lists
  every loop in the loop folder as a swipeable list with its bars, tempo, length and date. Tap one: it loads and
  plays (on the next bar when the looper is synced to the click), and with TAKE THE LOOP'S TEMPO on, the tempo and
  beats per bar follow the loop so the click and tempo-synced delays fit. Whole-bar loops are saved with their
  tempo and bars (an ACID chunk in the WAV, which DAWs read too); other WAVs play at their own length. The latest
  six loops in the looper panel jam the same way. A cross on each row deletes the loop (after asking).
- **Touch menus.** Every menu (main menu, block menus, knob and tuning menus) and every list of a combo box (audio
  devices, sample rates, MIDI channels and CCs ...) opens as a panel of big rows that scrolls by swiping, with
  ticks, headers, disabled items and submenus (BACK returns). Tap outside or Esc closes it.
- **Stage view in full screen: 16:10, locked.** In full screen (F11, the menu, or a window covering the whole
  display such as Game Mode) the stage view is laid out on 1280 x 800 - the Steam Deck's screen - and scaled as a
  whole; on a screen of another shape it gets bars instead of stretching. In a window it keeps the app's 1200 x 800.

## New in 0.10

- **Built-in EQ block** (pre-FX or post-FX, no plugin needed): low cut, bass, low mid and high mid (sweepable),
  treble, high cut and level. It replaces the Utility block in the picker; presets that already have a Utility block
  still load it.
- **Looper: SYNC TO CLICK** (looper panel). REC waits for the next bar line of the metronome and records from beat 1;
  with the click off, REC starts it and counts in one bar. PLAY after STOP also waits for the next bar. Loops close on
  a bar line, so they stay in time with the click and tempo-synced delays. Press again while it waits to cancel. The
  footswitch shows COUNT-IN / WAIT and the beats left.
- **Metronome dots on the stage view**: one dot per beat, the current beat lit (beat 1 in orange when accented), and
  the tempo - "CLICK OFF" when the metronome is stopped.
- **MUTE button** next to the master level in the footer (the master level reads MUTED while it is on).
- **Plugin preset import**: the preset's own input and output gain become the chain's input level and master level
  (they used to go on the first and last block).
- **Grouped amp / cab / EQ pushes blocks**: dragging the group along the row moves the blocks in its way into the
  empty slots on that side, in their order (before, they swapped into the cells the group left).
- **Volume pedal placement**: a volume pedal (built-in or Petrucci X) goes after the EQ (or the cab / amp when the row
  has none) and before the post-FX pedals (an EQ pedal may sit on either side of it).
- **Ropes**: a rope between blocks that share a plugin instance takes in its slack when the blocks come closer.
- **Swap model / add block**: the list is in A to Z order (the blocks that fit the slot first).

## Changed in 0.9.2

- Stage view: a single chain sits centred between the scene and the footswitches; with a parallel lane it moves up to fit both rows.
- The group link is just the chain-link icon (no circle).

## Changed in 0.9.1

- The clasp that groups amp, cab and EQ sits on top of the group, in the middle.
- Stage view: no "SIGNAL CHAIN" heading.

## New in 0.9

- **Stage view** (toolbar GRID | GEAR | STAGE, menu, or S): huge preset name and scene, the blocks as icons
  (switched-off ones dimmed, parallel lane drawn under its blocks), double-size footswitch cards showing what each
  switch does in the current mode, CPU and output bars. Footswitches keep working; tap to close, swipe for the
  next / previous preset.
- **New tuner**: arc gauge with a pointer, the note huge, how far off ("-7 cents tune up"), neighbouring notes,
  the strings of a 6 / 7 / 8-string guitar with the nearest one lit, tunings (standard, drop, half / whole step
  down, drop + half down), A = 415 .. 466 Hz with - / + (all remembered).
- **Built-in blocks**: Volume Pedal (MIDI-learn VOLUME to your expression pedal; minimum level, audio taper) and
  Utility (gain, balance, width, mono, invert phase) - no plugin needed.
- **Output EQ** (tap MASTER -> OUTPUT EQ): low cut, bass, mid + frequency, treble, high cut on the main output, for
  the room / PA. Global, not in presets.
- **Level matching** (tap MASTER): SET AS TARGET on a preset that sounds right, then MATCH LEVEL on the others -
  play for 6 s and the preset's master level is set so it is as loud as the target.
- **A/B compare**: with unsaved edits an A/B button appears next to GRID | GEAR | STAGE - flip between your edits
  (A) and the saved preset (B). Also in the menu.
- **Preset search and tags**: search box in PRESETS (name or tag), tag chips to filter, TAGS mode to tag a preset.
- **Copy / paste blocks**: block menu -> Copy block; paste from another block's menu (replaces it) or from the
  PASTE button when adding a block to an empty slot - in any preset, with all its settings.
- **Group amp, cab and EQ**: tap the link button on top of the amp, cab and EQ - dragging one moves all three
  (saved with the preset). Tap again to ungroup.
- **Spillover for scenes**: a delay / reverb (with its own instance) switched off by a scene or footswitch rings
  out instead of cutting off. Uses the SPILLOVER switch in AUDIO.
- **Touch gestures**: swipe across the preset name (or the stage view) for next / previous preset; spread two
  fingers on the blocks for the gear view, pinch for the grid.
- **Faster loading in separate-process mode**: a preset's new plugin instances start loading at the same time.

## Fixed in 0.9

- Gear view went blank after changing presets (throwing away a spare instance cleared every gear face).
- The "Loading preset" box only shows once a load takes more than a second (no flicker on quick changes).

## Fixed in 0.8.1

- **Crash when a rope snapped** (dragging a shared block away from its neighbours): the snapped halves were added to
  the list of ropes while it was being gone through, which left the app reading freed memory.

## New in 0.8

- **Faster preset loading**: a new preset's Amp, Cab and EQ now share one instance from the start (before, each loaded
  its own first: about 8 s wasted on your PC). **Keep one of each plugin loaded** (menu, on by default): after
  start-up one spare instance of every Neural DSP plugin is loaded in the background, so a preset never waits the
  3 - 7 s a plugin needs for its first instance (costs memory, roughly 100 - 200 MB per plugin).
- **Captures that fit the block**: the NAM browser shows a NAM Amp block only amp and full-rig captures, a NAM Pedal
  block only pedal captures (from the gear type inside each .nam file; files that do not say are listed last), and
  TONE3000 filters by the same gear. IR Cab blocks only take IRs.
- **Header**: GATE and TRANSPOSE side by side.
- **Shared instances as a rope**: blocks that run in one instance are tied by a thin rope (30 % opacity, same sag
  whatever its length). Drag a block out and its ropes stretch, past their limit they snap and the neighbours tie
  up; drop it next to blocks of the same plugin and it ties on again.
- **Spillover survives a quick second preset change**: a ringing tail keeps ringing on its own while the next preset
  plays (three presets can sound at once; a fourth change cuts the oldest tail).
- **Looper**: LOCK TO TEMPO (whole bars of the metronome's tempo and beats per bar: pressing just after a bar line
  closes the loop there, otherwise it records on to the end of the bar), three undo levels (UNDO 3 / 2 / 1, redo),
  and the latest saved loops as buttons in the looper panel.
- **TONE3000**: tone pictures in the list and a FAVOURITES button (your favourites on TONE3000; mark them on the
  website).

## New in 0.7

- **Metronome** (replaces the TEMPO button): CLICK in the footer starts / stops it and flashes on the beat; the button
  next to it opens the settings: BPM (-5 / -1 / +1 / +5, TAP), beats per bar 2-7, accent on beat 1, sound (soft,
  wood, bright), level and OUTPUT (MAIN, or its own pair 3/4, 5/6, 7/8 - e.g. headphones only; NeuralChain switches
  those outputs on). The click is made inside NeuralChain after the master level, on the same beat grid as the
  plugins' tempo-synced delays. Settings are global; SAVE IN PRESET stores them in the preset (it then applies them
  when it loads), LOAD FROM PRESET goes back to what the preset has. Live Logic: hold switch 4 = metronome on / off.
  Older presets' tempo is no longer applied (the tempo is global unless a preset saves it).
- **Looper** (footswitch mode LOOPER, or menu > Looper and recording): REC -> PLAY (closes the loop) -> DUB -> PLAY;
  STOP (hold: CLEAR); UNDO the last overdub (hold: REDO); SAVE LOOP as a WAV into `Documents\NeuralChain Loops`
  (changeable), LOAD LOOP, loop level. It runs on the master output, so it takes no block and keeps playing while
  you change presets. Free length up to 90 s (kept in samples, so locking it to bars can come later). Long-press a
  switch in LOOPER mode for the looper panel.
- **Recording**: TO FILE (hold switch 1 in LOOPER mode, or the looper panel) records what you hear (with the loop, without
  the click) to a 24-bit WAV in `Documents\NeuralChain Recordings`.
- **Spillover** (AUDIO, on by default, needs gapless): on a preset change the old preset stops getting the guitar but
  its delay / reverb tails ring out (released when quiet, at most 10 s).
- **Volume, octaver and pitch blocks**: a section that is one pedal on its own is a block now - Petrucci X's volume
  pedal (Post FX, knobs Gain and Mid Point - MIDI-learn an expression pedal to Gain), and octaver / pitch / whammy
  sections such as Gojira X's (Pre FX; not checked against a real Gojira X yet).
- **Arrange to share** (AUDIO, on by default): place blocks of one plugin in an order it cannot share and they are put
  into the plugin's own order, so they share one instance (a message says what moved).
- **TONE3000 inside the app**: in the NAM / IR browser, TONE3000 switches to TONE3000 itself. SIGN IN shows a code to
  enter at tone3000.com/activate; then search or browse trending, filter by gear and A1 / A2, pick a tone and one of its
  models - it is downloaded into `<captures folder>\TONE3000\<tone>` and loaded on the block. MY FILES goes back.
- **VST3 plugin** (`NeuralChain.vst3`, built next to the exe): the whole NeuralChain in a DAW track. The DAW plays the
  audio, the track's MIDI drives the footswitches (Live Logic CCs, program changes, expression pedals), the DAW's
  tempo drives the plugins and the metronome, and the chain is saved in the DAW project. Uses the plugin list of the
  NeuralChain app (open the app once so it finds your plugins).
- **Plugins in separate processes** (menu, experimental, off by default, needs a restart): every hosted plugin runs in
  its own helper process; if one crashes, its block goes silent and NeuralChain keeps running (a message says which).
  Costs a little CPU per audio block; plugin windows open as their own windows.
- **App icon** for the exe and window.

## New in 0.6

- **Shared instances** (AUDIO, SHARE INSTANCES, on by default): neighbouring blocks of the same plugin now run in
  ONE plugin instance - the plugin's own chain does what several isolated instances did. A preset built from
  Petrucci X's "Liquid Lead" (compressor, amp, cab, EQ, delay, reverb) runs in 1 instance instead of 6: one load,
  one plugin's CPU. Blocks that share are joined by a bar under their tiles and marked "1X"; the editor says which
  blocks share. Groups form and split by themselves when blocks are added, moved or removed. Blocks only share when
  the sound stays the same: they must follow the plugin's own order (pre FX -> amp -> cab / EQ -> post FX) and have
  no gain set between them - turning up a block's input or output gain inside a group gives it its own instance
  (back at 0 dB it rejoins). A block added next to a block of the same plugin loads no instance at all.
- **Gapless preset changes** (AUDIO, GAPLESS PRESET CHANGES, on by default): the old preset keeps playing while the
  new one is built, then they crossfade (30 ms). Its instances are kept as spares, so going back is quick.
  NeuralChain also loads instances in the background for the presets that may come next (next / previous / the
  same bank) when nothing else is loading.
- **NAM blocks** (Neural Amp Modeler captures, `.nam`): NAM Amp in the Amp category, NAM Pedal in Drive. Picking
  one opens the capture browser (your captures folder, default `Documents\NAM`, grouped by sub-folder, with search;
  CHANGE FOLDER, OPEN FILE, TONE3000 opens tone3000.com to download captures). Knobs: Input, Output, Bass, Mid,
  Treble, Normalize (to NAM's -18 dB reference). Captures trained at another sample rate than your interface are
  resampled (about 1 ms latency). NAM Amp with + MATCHING CAB adds an IR Cab.
- **IR Cab** (`.wav` impulse responses, default folder `Documents\IRs`): Level, Low Cut, High Cut.
- **NAM-only / Linux**: the built-in blocks need no plugins. The GitHub workflow now also builds a native Linux
  version (x86-64, Steam Deck: see `tools/linux/README-linux.txt`); without Neural DSP plugins the default chain is
  NAM Amp -> IR Cab.
- **Fix**: deleting a preset now also clears it from the footswitches' preset view.
- **Build**: the GitHub workflow can include ASIO (repository variable `ASIO_SDK_URL`, see Build) and
  `tools/sync-build.ps1` puts a build zip into your repo clone and pushes it.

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
          [ 1 ] [ 2 ] [ 3 hold: click ] [ 4 hold: tuner ] [ 5 hold: prev mode ] [ 6 hold: next mode ]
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
| SCENES  | scene A | B | C | D | E | F |
| STOMPS  | stomp 1 | 2 | 3 | 4 | 5 | 6 |
| PRESETS | preset A | B | C | D | bank - | bank + |
| LOOPER  | rec / play / dub (hold: to file - records the output) | stop (hold: clear) | save loop | mute loop | undo | redo |
| SETLIST | song preset 1 | 2 | 3 | 4 | previous song | next song |
| **hold** (every mode) | | | click on / off | tuner | previous mode | next mode |

- **Scenes** (A-F per preset) store which blocks are on, the amp channel, cab and - in KNOBS: THIS SCENE mode -
  every knob you turn. Switch to ALL SCENES in the block editor to change a knob everywhere at once. Tap the scene
  name in the toolbar (or long-press scene switch A / B on screen) to rename it or copy it to another scene.
- **Stomps**: each of switches 1-6 turns a block on/off. New pedals are assigned automatically; change it in the
  block menu (any switch) or by long-pressing stomp switch 1 or 2 on screen.
- **Presets**: 32 banks of 4 (A-D), stored in `%APPDATA%\NeuralChain\presets`. PRESETS (footer) lists them; tap to
  load, or choose SAVE HERE / DELETE first. Edits are saved when you switch presets (menu: "Save edits when switching
  presets"), Ctrl+S saves. Your 0.3 chain becomes preset 01A on the first start.
- **Tuner**: hold switch 4, press T or use the menu. The output is muted while it is open; any switch closes it.
- **Tempo / metronome**: CLICK in the footer (settings: the button next to it, with TAP), or let the Live Logic's MIDI
  clock set the tempo - delays and modulation in the plugins and the metronome follow it.
- **Looper**: the fourth footswitch mode (REC/PLAY/DUB, STOP, SAVE LOOP, MUTE, UNDO, REDO; hold 1 = to file (records the output), hold 2 = clear).

### Blackstar Live Logic setup

1. Connect it by USB - NeuralChain enables it automatically (MIDI drawer shows the inputs and the last message).
2. Rear MODE switch to **CUSTOM**: the six switches send CC 0-5 (factory default), which NeuralChain uses. If yours
   send CC 1-6 instead, NeuralChain notices on the first press of switch 6 and shifts its mapping; for any other
   numbers, MIDI > **LEARN SWITCHES** and press switches 1 to 6.
3. In the Live Logic editor set the six switches to **Momentary** (ON 127 / OFF 0) so taps and holds can be told
   apart. With Toggle every message counts as a tap and holds are not available (set TOGGLE in the MIDI drawer).
4. **PATCH** mode works too: switches 1-4 send program changes in banks of four and 5 / 6 change the bank - program
   change N loads preset N (bank N/4, preset N%4), the same layout as NeuralChain's library.
5. **EXP 1 / EXP 2**: give them CC numbers in the Live Logic editor (not 0-5), then long-press a knob in NeuralChain,
   choose MIDI learn and move the pedal. Mappings are saved with the preset.
6. Optional: the Live Logic's internal clock and tap switch set the tempo (MIDI drawer: MIDI CLOCK SETS TEMPO).

Keys: 1-6 footswitches, T tuner, left / right previous / next preset, Ctrl+S save, Ctrl+N new, Ctrl+O import,
F11 full screen, Esc close, Ctrl+T touch controls (no mouse pointer).

## How the splitting works

Neural DSP's "X" plugins (Petrucci X, Nolly X, Plini X, Darkglass Ultimate ...) store their settings as a model with
sections - pre FX, amp, cab, EQ, post FX - each with its own on/off switch, and an on/off switch per pedal.
(This was read from the presets and saved states on your PC.)

Every module in the chain is **a plugin instance in which everything else is switched off**. That is what
makes Amp (Petrucci X) -> Cab (Plini X) -> EQ (Darkglass Ultimate) possible. Neighbouring modules of the same plugin
share one instance with all of their sections on (see Shared instances above). Rules:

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
`NeuralChain.pdb` next to it - keep it for reading crash reports), the plugin
`build\NeuralChainPlugin_artefacts\Release\VST3\NeuralChain.vst3` (copy that folder to
`C:\Program Files\Common Files\VST3`). `-DNEURALCHAIN_PLUGIN=OFF` builds the app only. The GitHub workflow in
`.github/workflows` builds the same and uploads the exe, pdb and plugin.

ASIO (optional): `cmake -B build -DNEURALCHAIN_ASIO_SDK_PATH=C:/SDKs/asiosdk` (folder containing `common\asio.h`).
On GitHub: Settings > Secrets and variables > Actions > Variables > New repository variable `ASIO_SDK_URL` = the
download link of Steinberg's ASIO SDK zip (e.g. `https://www.steinberg.net/asiosdk`); the Windows job then
downloads it and builds with ASIO. Without the variable it builds without ASIO, as before.

The NAM core (NeuralAmpModelerCore v0.6.0, MIT) and Eigen 3.4.0 are fetched at configure time like JUCE
(`-DNEURALCHAIN_WITH_NAM=OFF` leaves the NAM block out).

### Linux (Ubuntu 22.04 or newer, Steam Deck)

```
sudo apt install build-essential cmake ninja-build libasound2-dev libjack-jackd2-dev libfreetype-dev \
  libfontconfig1-dev libx11-dev libxcomposite-dev libxcursor-dev libxext-dev libxinerama-dev libxrandr-dev \
  libxrender-dev libgl1-mesa-dev libcurl4-openssl-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

The GitHub workflow builds this too and uploads `NeuralChain-linux-x64.tar.gz`.

### Uploading a build zip to GitHub

`tools/sync-build.ps1` unpacks a NeuralChain zip over your local clone of the repo (deleting files that are not in
the zip), commits and pushes - which starts the build:

```
powershell -ExecutionPolicy Bypass -File tools\sync-build.ps1 -Zip "$HOME\Downloads\NeuralChain-0.6.zip" -Repo "$HOME\source\NeuralChain"
```

## Known limitations

- Only Neural DSP plugins with the "X" state model can be split (all of yours that are installed). Others are listed
  under PLUGINS as "cannot be split".
- Blocks of different plugins (or of one plugin in an order the plugin cannot do) still need one instance each.
- Shared instances assume the plugin's internal order is pre FX -> amp -> cab / EQ -> post FX, with pedals in the
  order the plugin's state lists them. If a group ever sounds different from separate blocks, switch SHARE
  INSTANCES off (AUDIO) and tell me which blocks.
- In a shared group, switching an amp, cab or EQ block on / off goes through the plugin's state (a short glitch is
  possible); pedals switch through their own parameter as before.
- Gapless changes build the new preset next to the playing one: for a moment both use CPU, and the playing preset's
  instances stay loaded as spares (memory). Background preparation loads plugin instances on the main thread, which
  can make the screen stop responding for a moment while you are not changing anything.
- NAM: mono (the left input), like the NAM plugin. A big standard capture uses a good part of one CPU core.
- Pedal order of presets built from plugin presets follows the usual signal order (comp / wah, drives, modulation,
  delay, reverb); check it against the plugin if it matters.
- Scene changes switch pedals through the plugins' own host parameters (instant). Knobs that have no host parameter
  and the amp channel go through the plugin state, which can cause a short glitch on a scene change.
- Controls that cannot be matched to a host parameter are applied on knob release (via the plugin state) and some
  (unknown units) are only editable in the plugin window. The first run writes `profiles\*.xml` - with those the
  matching can be tightened.
- Chains saved by 0.1 / 0.2 (whole-plugin slots) cannot be opened in the module layout.
- In-process hosting (the default): a plugin that crashes during playback takes the app down (a crash report is
  written). Separate-process mode avoids that (and restarts a crashed plugin by itself) but costs a little CPU per
  plugin and has not been tested much with Neural DSP plugins yet - try it at home before a show.
- Metronome on its own outputs: only if the interface has them; otherwise the click plays on the main output.
- Looper: one loop, up to 90 s / 3 min / 5 min, three undo levels. A sample-rate change keeps the loop (resampled,
  stopped) but not its undo history. 5 min takes about 575 MB at 48 kHz (twice that at 96 kHz).
- TONE3000: needs a free TONE3000 account; searches are rate-limited by TONE3000. Favourites are marked on the
  website (the API has no way to add them).
- Keeping one of each plugin loaded loads them on the main thread: for a few seconds after start-up the screen can
  stop responding while each plugin starts.
- VST3 plugin: no plugin scanning inside the DAW (uses the app's list); the metronome, looper, recorder and tuner are
  shared by all NeuralChain instances in one DAW (one instance per project works best); MIDI clock is replaced by
  the DAW tempo.
- Spillover: with three presets already sounding, a further change cuts the oldest tail.

## Roadmap

1. Tune the parameter matching from the profiles
2. Load plugins in parallel (separate-process mode)
