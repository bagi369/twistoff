#!/bin/sh
# Builds the app for Linux with GNUstep and a pretend trackpad.
# Needs: clang gnustep-devel. Run it with SIM=1 (see platform_sim.m).
set -e
cd "$(dirname "$0")/.."
mkdir -p build
flags=$(gnustep-config --objc-flags | sed 's/-MMD -MP//; s/-Wall//')
gcc_dir=$(dirname "$(gcc -print-libgcc-file-name)")  # clang does not look here for objc.h
clang -std=gnu11 -Wall -Wextra -include tests/gnustep_compat.h $flags -isystem "$gcc_dir/include" \
    -o build/twistoff-sim src/main.m src/dial.m src/knob.c tests/platform_sim.m \
    $(gnustep-config --gui-libs) -L"$gcc_dir" -lm
