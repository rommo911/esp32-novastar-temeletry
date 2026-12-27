#!/usr/bin/env bash
# Build one or more targets and collect the release files in dist/.
# Needs an ESP-IDF 6.1 shell (or the dev container). Usage: tools/build.sh esp32s3 esp32
set -euo pipefail
cd "$(dirname "$0")/.."
targets=("${@:-esp32s3}")
mkdir -p dist
for target in "${targets[@]}"; do
    build="build/$target"
    idf.py -B "$build" -D SDKCONFIG="$build/sdkconfig" -D IDF_TARGET="$target" build
    idf.py -B "$build" -D SDKCONFIG="$build/sdkconfig" merge-bin -o full.bin
    board=$(sed -n 's/^#define CONFIG_STATION_BOARD_ID "\(.*\)"/\1/p' "$build/config/sdkconfig.h")
    cp "$build/weather-station.bin" "dist/weather-station-$board.bin"
    cp "$build/full.bin" "dist/weather-station-$board-first-flash.bin"
done
