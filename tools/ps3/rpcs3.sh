#!/bin/bash
# Runs a program in the RPCS3 emulator, without a window on the desktop.
#
#   tools/ps3/rpcs3.sh [-t seconds] [-n] [-u text] target [console command...]
#
#   -t N     stop after N seconds (default 40)
#   -n       no graphics (null renderer, starts faster)
#   -u TEXT  stop as soon as the log contains TEXT
#   -a ARGS  arguments for the engine, separated by spaces
#
# The emulator uses its own folder ($RPCS3_DIR), not the user's RPCS3 settings.
# The program's folder is dev_hdd0/game/<title>/USRDIR in there.
. "$(dirname "$0")/env.sh"
seconds=40; graphics=1; until=; arguments=
while getopts "t:nu:a:" option; do
  case $option in
    t) seconds=$OPTARG ;;
    n) graphics=0 ;;
    u) until=$OPTARG ;;
    a) arguments=$OPTARG ;;
    *) exit 2 ;;
  esac
done
shift $((OPTIND - 1))
target=$1; shift

export XDG_CONFIG_HOME=$RPCS3_DIR/config XDG_CACHE_HOME=$RPCS3_DIR/cache
home=$XDG_CONFIG_HOME/rpcs3
app=$home/dev_hdd0/game/$title
mkdir -p "$app/USRDIR"
cp "$build/ps3/$target-app/PARAM.SFO" "$build/ps3/$target-app/ICON0.PNG" "$app/"
cp "$build/ps3/$target-app/$target.fake.self" "$app/USRDIR/EBOOT.BIN"
printf '%s\n' $arguments > "$app/USRDIR/arguments.txt"

config=$RPCS3_DIR/run.yml
renderer=Vulkan; [ $graphics = 0 ] && renderer=Null
cat > "$config" <<EOF
Core:
  PPU Decoder: Recompiler (LLVM)
  SPU Decoder: Recompiler (LLVM)
  Max LLVM Compile Threads: 10
  LLVM Precompilation: false
Video:
  Renderer: $renderer
  Resolution: 1920x1080
  Aspect ratio: 16:9
  Frame limit: Auto
  Write Color Buffers: true
  Read Color Buffers: true
  Resolution Scale: 100
  Shader Mode: Async Recompiler (multi-threaded)
  VSync: false
  Shader Compiler Threads: 4
Audio:
  Renderer: Null
Input/Output:
  Keyboard: "Null"
  Mouse: "Null"
Net:
  Internet enabled: Connected
Miscellaneous:
  Automatically start games after boot: true
  Exit RPCS3 when process finishes: true
  Show shader compilation hint: false
  Show PPU compilation hint: false
  Play music during boot sequence: false
EOF

log=$RPCS3_DIR/run.log
: > "$log"
if [ $graphics = 1 ]; then
  nice -n 5 gamescope --backend headless -W 1920 -H 1080 -w 1920 -h 1080 -- \
    "$RPCS3_DIR/rpcs3.AppImage" --no-gui --config "$config" "$app/USRDIR/EBOOT.BIN" > "$log" 2>&1 &
else
  QT_QPA_PLATFORM=offscreen nice -n 5 "$RPCS3_DIR/rpcs3.AppImage" --headless --config "$config" "$app/USRDIR/EBOOT.BIN" > "$log" 2>&1 &
fi
pid=$!
python3 "$root/tools/ps3/console.py" --host 127.0.0.1 --wait 25 --seconds "$seconds" ${until:+--until "$until"} "$@"
# Ask the program to end itself, then make sure the emulator is gone.
python3 "$root/tools/ps3/console.py" --host 127.0.0.1 --wait 1 --seconds 3 quit > /dev/null 2>&1
for i in $(seq 20); do kill -0 $pid 2>/dev/null || break; sleep 0.25; done
kill $pid 2>/dev/null
wait $pid 2>/dev/null
grep -aE '·[FE] |Access violation|exception' "$XDG_CACHE_HOME/rpcs3/RPCS3.log" 2>/dev/null | grep -avE 'sys_net|TODO' | cut -c1-260 | sort | uniq -c | sort -rn | head -n 12
exit 0
