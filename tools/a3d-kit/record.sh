#!/bin/sh
# On Linux: records what the PC plays into a3d.wav, next to this file.  Ctrl+C stops it.
cd "$(dirname "$0")" || exit 1
trap 'echo; echo "stopped"' INT
if command -v parecord > /dev/null; then
    echo "Recording into a3d.wav.  Press Ctrl+C to stop."
    parecord -d @DEFAULT_MONITOR@ --latency-msec=20 --file-format=wav --format=s16le --rate=48000 --channels=2 a3d.wav
elif command -v pw-record > /dev/null; then
    echo "Recording into a3d.wav.  Press Ctrl+C to stop."
    pw-record -P '{ stream.capture.sink=true }' --format s16 --rate 48000 --channels 2 a3d.wav
else
    echo "Neither parecord nor pw-record is here: install pulseaudio-utils or pipewire's tools."; exit 1
fi
ls -l a3d.wav
