#!/usr/bin/env bash
# Lance GPS Viewer — version C++ / Qt.
# Usage : ./runGPSLoRaQt.sh [parcours.json | trace.txt]
# Compile d'abord l'application si l'exécutable n'existe pas encore
# (pour recompiler après une modification : ./buildGPSLoRaQt.sh).
cd "$(dirname "$0")"
BIN=gps_viewer_qt/build/gps_viewer_qt
if [ ! -x "$BIN" ]; then
    echo "Exécutable absent : compilation…"
    ./buildGPSLoRaQt.sh || exit 1
fi
exec "$BIN" "$@"
