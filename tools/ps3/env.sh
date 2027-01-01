# Sourced by the other scripts: toolchain, folders, settings.
#
# Settings come from the environment or from tools/ps3/local.sh (not in Git):
#   PS3DEV      ps3dev toolchain            (default ~/ps3dev)
#   PS3_HOST    address of the console      (needed by deploy.sh and console.py)
#   RPCS3_DIR   folder with rpcs3.AppImage  (default ~/rpcs3)
#   PS3_BUILD   build folder                (default build-ps3; build-align checks
#               for unaligned accesses, build-leaks can list all blocks of memory,
#               build-profile measures the parts of a frame)
#   THIEF_DATA  the user's Thief Gold copy  (default ~/thief_gold)
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
[ -f "$root/tools/ps3/local.sh" ] && . "$root/tools/ps3/local.sh"
export PS3DEV=${PS3DEV:-$HOME/ps3dev}
export PSL1GHT=$PS3DEV
export PATH=$PATH:$PS3DEV/bin:$PS3DEV/ppu/bin:$PS3DEV/spu/bin
export RPCS3_DIR=${RPCS3_DIR:-$HOME/rpcs3}
export THIEF_DATA=${THIEF_DATA:-$HOME/thief_gold}
title=THGD00001
build=$root/${PS3_BUILD:-build-ps3}
