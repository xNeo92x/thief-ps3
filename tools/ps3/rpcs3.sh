#!/bin/bash
# Runs a program in the RPCS3 emulator, without a window on the desktop, and
# prints what it wrote. Ends early when the program crashes or ends.
#
#   tools/ps3/rpcs3.sh [options] target [console command...]
#
#   -t N     stop N seconds after the program's first output (default 40)
#   -u TEXT  stop as soon as the output contains TEXT
#   -w TEXT  send the console commands once the output contains TEXT
#   -a ARGS  arguments for the engine, separated by spaces
#   -c LIST  console commands for the first frame, separated by ";"
#   -l N     print the last N lines (default 60)
#   -m LIST  more commands for rpcs3_gdb.py after a crash, for example "mem=r3:64"
#   -n       no graphics (null renderer)
#
# After a crash the registers and the call chain are printed.
#
# The emulator uses its own folder ($RPCS3_DIR), not the user's RPCS3 settings.
# The program's folder is dev_hdd0/game/<title>/USRDIR in there.
. "$(dirname "$0")/env.sh"
seconds=40; graphics=1; until=; after=; arguments=; commands=; lines=60; memory=
while getopts "t:nu:w:a:c:l:m:" option; do
  case $option in
    t) seconds=$OPTARG ;;
    n) graphics=0 ;;
    u) until=$OPTARG ;;
    w) after=$OPTARG ;;
    a) arguments=$OPTARG ;;
    c) commands=$OPTARG ;;
    l) lines=$OPTARG ;;
    m) memory=$OPTARG ;;
    *) exit 2 ;;
  esac
done
shift $((OPTIND - 1))
target=$1; shift

export XDG_CONFIG_HOME=$RPCS3_DIR/config XDG_CACHE_HOME=$RPCS3_DIR/cache
# No sound on this computer: the emulator does not reach its sound server.
export PULSE_SERVER=unix:/nonexistent PIPEWIRE_REMOTE=nonexistent
home=$XDG_CONFIG_HOME/rpcs3
app=$home/dev_hdd0/game/$title
mkdir -p "$app/USRDIR"
cp "$build/ps3/$target-app/PARAM.SFO" "$build/ps3/$target-app/ICON0.PNG" "$app/"
cp "$build/ps3/$target-app/$target.fake.self" "$app/USRDIR/EBOOT.BIN"
printf '%s\n' $arguments "commands=$commands" > "$app/USRDIR/arguments.txt"

config=$RPCS3_DIR/run.yml
renderer=Vulkan; [ $graphics = 0 ] && renderer=Null
cat > "$config" <<EOF
Core:
  PPU Decoder: Recompiler (LLVM)
  SPU Decoder: Recompiler (LLVM)
  Max LLVM Compile Threads: 14
  LLVM Precompilation: false
Video:
  Renderer: "$renderer"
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
  Renderer: "Null"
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
  GDB Server: 127.0.0.1:2345
EOF

console() { python3 "$root/tools/ps3/console.py" --host 127.0.0.1 "$@" > /dev/null 2>&1; }
log=$XDG_CACHE_HOME/rpcs3/RPCS3.log
output=$XDG_CACHE_HOME/rpcs3/TTY.log
: > "$log"; : > "$output"
if [ $graphics = 1 ]; then
  nice -n 5 gamescope --backend headless -W 1920 -H 1080 -w 1920 -h 1080 -- \
    "$RPCS3_DIR/rpcs3.AppImage" --no-gui --config "$config" "$app/USRDIR/EBOOT.BIN" > "$RPCS3_DIR/run.log" 2>&1 &
else
  QT_QPA_PLATFORM=offscreen nice -n 5 "$RPCS3_DIR/rpcs3.AppImage" --headless --config "$config" \
    "$app/USRDIR/EBOOT.BIN" > "$RPCS3_DIR/run.log" 2>&1 &
fi
pid=$!
trap 'kill $pid 2>/dev/null; wait $pid 2>/dev/null; exit 1' TERM INT

began=$SECONDS; first=; frozen=0; result="time is up"
while :; do
  if ! kill -0 $pid 2>/dev/null; then result="the program ended"; break; fi
  if grep -qa "Emulation has been frozen" "$log"; then frozen=1; result="the program crashed"; break; fi
  if [ -s "$output" ]; then
    [ -z "$first" ] && first=$SECONDS
    if [ $# -gt 0 ] && { [ -z "$after" ] || grep -qaF -- "$after" "$output"; }; then
      console --wait 10 --seconds 1 "$@"
      set --
    fi
    if [ -n "$until" ] && grep -qaF -- "$until" "$output"; then result="found \"$until\""; break; fi
    [ $((SECONDS - first)) -ge $seconds ] && break
  elif [ $((SECONDS - began)) -ge 120 ]; then
    result="no output after 120 s"; break
  fi
  sleep 0.2
done
echo "== $result; $((${first:-$SECONDS} - began)) s to the first output, $((SECONDS - ${first:-$SECONDS})) s after it"

if [ $frozen = 1 ]; then
  elf=$(find "$build" \( -name "$target.elf" -o -name "$target" \) -type f | head -n 1)
  [ "$target" = thief2 ] && elf=$build/thief-runner
  thread=$(grep -a "Access violation\|·F " "$log" | grep -ao 'PPU\[0x[0-9a-f]*' | head -n 1)
  timeout 30 python3 "$root/tools/ps3/rpcs3_gdb.py" "$elf" "thread=${thread#PPU\[0x}" crash $memory > "$RPCS3_DIR/gdb.log" 2>&1
else
  # Ask the program to end itself, then make sure the emulator is gone.
  console --wait 1 --seconds 2 quit
  for i in $(seq 20); do kill -0 $pid 2>/dev/null || break; sleep 0.2; done
fi
kill $pid 2>/dev/null
wait $pid 2>/dev/null
tail -n "$lines" "$output"
grep -aE '·[FE] |Access violation' "$log" |
  grep -avE 'sys_net|TODO|sudo memory|EBADF|bootflag|name registeration' | cut -c1-240 | tail -n 8
[ $frozen = 1 ] && cat "$RPCS3_DIR/gdb.log"
exit 0
