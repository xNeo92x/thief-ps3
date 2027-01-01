#!/bin/bash
# Builds the PS3 programs: tools/ps3/build.sh [target...]
set -e
. "$(dirname "$0")/env.sh"
if [ ! -f "$build/build.ninja" ]; then
  check=OFF; [ "${PS3_BUILD:-}" = build-align ] && check=ON
  bounds=OFF; [ "${PS3_BUILD:-}" = build-bounds ] && bounds=ON
  leaks=OFF; [ "${PS3_BUILD:-}" = build-leaks ] && leaks=ON
  profile=OFF; [ "${PS3_BUILD:-}" = build-profile ] && profile=ON
  [ $bounds = ON ] && profile=ON # the parts tell where the engine was
  cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE="$root/cmake/ps3.toolchain.cmake" -DPS3DEV="$PS3DEV" \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DPS3_CHECK_ALIGNMENT=$check -DPS3_FIND_LEAKS=$leaks \
    -DPS3_PROFILE=$profile -DPS3_CHECK_BOUNDS=$bounds
fi
cmake --build "$build" ${1:+--target "$@"}
# The PS3 cannot read or write a float at every address, and only the real one tells.
if [ "$build/thief-runner" -nt "$build/floats-checked" ]; then
  python3 "$root/tools/ps3/checkfloats.py" ppu-objdump "$build/thief-runner"
  touch "$build/floats-checked"
fi
