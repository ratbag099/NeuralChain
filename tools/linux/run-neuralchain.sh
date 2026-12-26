#!/bin/sh
# Starts NeuralChain. On systems with PipeWire (Steam Deck / SteamOS, most current distributions) it runs through
# PipeWire's JACK layer, which gives the lowest latency; otherwise ALSA / JACK are used directly.
cd "$(dirname "$0")"
# Audio buffer in samples (at 48 kHz): PipeWire decides it, the app cannot. Smaller = less delay, larger = fewer dropouts.
# Another size: NEURALCHAIN_BUFFER=128 ./run-neuralchain.sh, or in Steam's launch options: NEURALCHAIN_BUFFER=128 %command%
export PIPEWIRE_LATENCY="${PIPEWIRE_LATENCY:-${NEURALCHAIN_BUFFER:-256}/48000}"
if command -v pw-jack >/dev/null 2>&1; then
    exec pw-jack ./NeuralChain "$@"
fi
exec ./NeuralChain "$@"
