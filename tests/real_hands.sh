#!/bin/sh
# How often does ordinary trackpad use set the knob off by mistake?
#
# Fetches 239 recordings from 31 touchpads, which the ChromeOS team keeps to test
# its own gestures, and runs the tracker over every one. Many are of awkward
# touches. Needs git, python3 and a C compiler.
set -e
cd "$(dirname "$0")/.."
mkdir -p build
[ -d build/touchpad-tests ] || git clone --quiet --depth 1 \
    https://github.com/chromium-full-mirror/chromiumos_platform_touchpad-tests build/touchpad-tests
python3 tests/real_hands.py build/touchpad-tests > build/real_hands.csv
${CC:-cc} -std=gnu11 -O2 -o build/replay src/knob.c tests/replay.c -lm
./build/replay build/real_hands.csv
