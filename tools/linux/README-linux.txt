NeuralChain for Linux (x86-64, also Steam Deck)
===============================================

What works here
- The built-in blocks: NAM Amp, NAM Pedal (Neural Amp Modeler captures, .nam) and IR Cab (cabinet impulse
  responses, .wav). Neural DSP plugins are Windows / macOS only, so on Linux NeuralChain runs NAM-only.
- Everything else: grid, scenes, stomps, presets, MIDI foot controller, tuner, gapless preset changes.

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
- Steam Deck CPU: a standard NAM capture uses a good part of one core; "feather" / "lite" captures use much less.
