#!/usr/bin/env bash
# Build boards and collect the release files in dist/. No argument: the released ones.
# Needs an ESP-IDF 6.1 shell (or the dev container). Usage: tools/build.sh esp32s3-wifi
set -euo pipefail
cd "$(dirname "$0")/.."
boards=("$@")
if [ ${#boards[@]} -eq 0 ]; then
    boards=(waveshare-s3-sim7670g esp32s3-sim800c esp32s3-wifi esp32-sim800c esp32-wifi)
fi
mkdir -p dist
for board in "${boards[@]}"; do
    [ -f "boards/$board.defaults" ] || { echo "unknown board: $board (see boards/)" >&2; exit 1; }
    target=esp32s3
    [[ $board == esp32-* ]] && target=esp32
    build="build/$board"
    idf=(idf.py -B "$build" -D SDKCONFIG="$build/sdkconfig" -D IDF_TARGET="$target"
         -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/$board.defaults")
    "${idf[@]}" build
    "${idf[@]}" merge-bin -o full.bin
    built=$(sed -n 's/^#define CONFIG_STATION_BOARD_ID "\(.*\)"/\1/p' "$build/config/sdkconfig.h")
    [ "$built" = "$board" ] || { echo "built $built instead of $board: delete $build" >&2; exit 1; }
    cp "$build/weather-station.bin" "dist/weather-station-$board.bin"
    cp "$build/full.bin" "dist/weather-station-$board-first-flash.bin"
done
