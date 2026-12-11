#!/usr/bin/env bash
# Compile GPS Viewer — version C++ / Qt (gps_viewer_qt/).
# Usage : ./buildGPSLoRaQt.sh [--clean] [--debug] [--test]
#   --clean   repart d'un répertoire de build vide
#   --debug   compile en mode Debug (Release par défaut)
#   --test    lance les tests unitaires après la compilation
set -e
cd "$(dirname "$0")"
SRC=gps_viewer_qt
BUILD=gps_viewer_qt/build
TYPE=Release
CLEAN=0
TEST=0
for arg in "$@"; do
    case "$arg" in
        --clean) CLEAN=1 ;;
        --debug) TYPE=Debug ;;
        --test)  TEST=1 ;;
        -h|--help) sed -n '2,6p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Option inconnue : $arg (voir --help)" >&2; exit 1 ;;
    esac
done

[ "$CLEAN" = 1 ] && rm -rf "$BUILD"

# (Re)configuration si le build n'existe pas ou si le type change
if [ ! -f "$BUILD/CMakeCache.txt" ] \
   || ! grep -q "^CMAKE_BUILD_TYPE:STRING=$TYPE$" "$BUILD/CMakeCache.txt"; then
    GEN=()
    [ ! -f "$BUILD/CMakeCache.txt" ] && command -v ninja >/dev/null && GEN=(-G Ninja)
    cmake -S "$SRC" -B "$BUILD" "${GEN[@]}" -DCMAKE_BUILD_TYPE="$TYPE"
fi

cmake --build "$BUILD" -j"$(nproc)"
echo "Compilation terminée : $BUILD/gps_viewer_qt ($TYPE)"

if [ "$TEST" = 1 ]; then
    ctest --test-dir "$BUILD" --output-on-failure
fi
