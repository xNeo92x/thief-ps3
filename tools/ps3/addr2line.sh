#!/bin/bash
# Names the functions of the addresses in a crash report:
#   tools/ps3/addr2line.sh target 0x123456...
. "$(dirname "$0")/env.sh"
target=$1; shift
elf=$(find "$build" -name "$target.elf" -o -name "$target" -type f | head -n 1)
ppu-addr2line -e "$elf" -f -C -p "$@"
