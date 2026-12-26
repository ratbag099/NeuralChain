NeuralChain for Linux (x86-64, also Steam Deck)
===============================================

What works here
- The built-in blocks: NAM Amp, NAM Pedal (Neural Amp Modeler captures, .nam), IR Cab (cabinet impulse
  responses, .wav), EQ and Volume - no plugins needed.
- Neural DSP (and other Windows) plugins through Bottles + yabridge - see below.
- Everything else: grid, scenes, stomps, presets, MIDI foot controller, tuner, gapless preset changes.

Windows plugins (Neural DSP) with Bottles
1. Install Bottles (Discover / Flathub) and create a bottle ("Application" environment is fine).
2. In the bottle: Run Executable... and run the Neural DSP installer(s). Activate the plugins once if they ask
   (each plugin's standalone .exe can be run from the bottle for that).
3. Install yabridge (no root needed): download the newest yabridge-*.tar.gz from
   github.com/robbert-vdh/yabridge/releases and unpack it into ~/.local/share (you get ~/.local/share/yabridge).
   yabridge needs Wine Staging 9.x; the Bottles runner "soda" / "caffe" 9.x works - Wine 9.22 / 10 do not yet.
4. Start NeuralChain and open PLUGINS > Rescan. NeuralChain finds the bottle, adds its VST3 folder to yabridge
   (yabridgectl add + sync) and scans the Linux copies in ~/.vst3/yabridge. The first scan starts Wine for each
   plugin and takes a while.
   PLUGINS shows what it found: the bottles, how many Windows plugins, whether yabridge is installed and linked.
- Each plugin runs with the Wine of the bottle it is installed in (the bottle's runner) - SteamOS needs no system
  Wine. To use another Wine for all plugins, start NeuralChain with NEURALCHAIN_WINE=/path/to/wine (or set
  WINELOADER yourself).
- Plugin presets: "From plugin presets" reads C:\ProgramData\Neural DSP inside the bottle.
- If a plugin does not load, the log (~/.config/NeuralChain/logs) has the yabridgectl output; "yabridgectl status"
  in a terminal shows what yabridge sees.

Start
- Unpack, then run ./run-neuralchain.sh (uses PipeWire's JACK layer when it is there) or ./NeuralChain.
- Steam Deck: switch to Desktop Mode, unpack in your home folder, run run-neuralchain.sh. To start it from
  Game Mode, add run-neuralchain.sh as a non-Steam game.

Captures and IRs
- Put .nam captures into ~/Documents/NAM and IRs into ~/Documents/IRs (or choose other folders in the
  capture browser: CHANGE FOLDER). TONE3000 (tone3000.com) has thousands of shared captures and IRs.
- Add a block, pick NAM Amp / NAM Pedal / IR Cab, and tap a file in the browser that opens.

Audio
- AUDIO drawer: choose JACK (PipeWire) or ALSA and your interface. 128 or 256 samples is a good start.
- With JACK (PipeWire) the app cannot set the buffer: run-neuralchain.sh asks for 256 samples. Another size: start it
  with NEURALCHAIN_BUFFER=128 (or 512 if it drops out); in Steam > Properties > Launch options:
  NEURALCHAIN_BUFFER=128 %command%
  Tap CPU in the header to see the round-trip latency.
- Before a gig: in SteamOS set the sleep and screen-dim timers to "never" (Settings > Power / Display). NeuralChain asks
  the system to stay awake, but Game Mode may not listen, and a foot controller does not count as activity.
- Steam Deck CPU: a standard NAM capture uses a good part of one core; "feather" / "lite" captures use much less.
