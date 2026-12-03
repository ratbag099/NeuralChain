#!/bin/sh
# Starts NeuralChain. On systems with PipeWire (Steam Deck / SteamOS, most current distributions) it runs through
# PipeWire's JACK layer, which gives the lowest latency; otherwise ALSA / JACK are used directly.
cd "$(dirname "$0")"
if command -v pw-jack >/dev/null 2>&1; then
    exec pw-jack ./NeuralChain "$@"
fi
exec ./NeuralChain "$@"
