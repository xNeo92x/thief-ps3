# Thief Gold on the PlayStation 3: design and state

## The machine, measured

All numbers come from `ps3/hwtest` on the real console (custom firmware 4.93,
RSX at 500 MHz, video memory at 650 MHz) on 2026-12-31.

| What | Result |
| --- | --- |
| Output | 1920x1080, triple buffered, 60 fps without a late frame |
| Free memory at the start | 203 MB main, 234 MB video |
| 1080p layer, colour only | 0.60 ms |
| 1080p layer, texture (mipmaps) | 0.60-0.70 ms |
| the same without mipmaps, 1.6x smaller | 2.6 ms: always use mipmaps |
| 1080p layer, texture x lightmap, z test and write | 1.0-1.25 ms |
| the same with 4x anisotropic filter | 1.8 ms |
| the same hidden behind a nearer layer (zcull) | 0.17 ms |
| Clear colour and z | 0.87 ms |
| 40,000 small triangles, 120,000 vertices of 28 bytes | 1.6-1.9 ms |
| Draw call | PPU 0.05 us, with a texture change 0.25 us; RSX 0.7 us |
| memcpy in main memory | 2,100 MB/s (C library: 386) |
| memcpy to video memory | 1,240 MB/s (C library: 694) |
| memset to 0 | 11,500 MB/s |
| Memory latency (L2 miss) | 143 ns, about 460 cycles |
| malloc and free | 1.1 us |

What follows from it: the RSX has plenty of room for Thief at 1080p (three full
layers with lightmaps take under 4 ms), and draw calls are cheap. The PPE is the
narrow place. It works in order, misses cost 460 cycles, and the engine's logic,
scripts and culling have to share it. So the CPU must not touch single vertices
or pixels: static data goes to video memory once, and the CPU only picks what
is visible.

## Decisions

- **Clean start.** The base is the upstream engine, not the PS2 port. Only the
  controls are taken from there.
- **Byte order.** The PS3 is big-endian, all game files are little-endian. The
  engine converts while loading (and back while saving), so the user's files
  stay as they are and savegames remain compatible with the PC version.
- **Renderer.** World geometry is static: one vertex buffer per mission in video
  memory, drawn in batches by texture and lightmap page, base texture times
  lightmap in one pass. Models are transformed and lit in vertex programs.
- **Picture.** 3D is drawn at 1920x1080 with a real 16:9 view. The engine's 2D
  canvas for the HUD has 960x540 points, which the RSX doubles; the menus have
  640x480. The size is fixed: when the game mode had to change it, it started
  twice, and the second start ended the ambient sounds.
- **Flips** are commands in the RSX's command buffer. Requesting them from the
  vblank handler gave 30 fps on the console: a request made in the vblank only
  takes effect in the next one.
- **Sound** is mixed on an SPU, see below.
- **Clock.** The engine's milliseconds count from the start of the program (from
  10,000 on, because 0 means "long ago" in places). The console's own uptime does
  not fit into the engine's floats after some days.
- **Memory.** Textures, lightmaps, buffers and geometry live in video memory.
  Main memory is large enough to keep a mission's data loaded.

## Sound

One SPU mixes everything; the PPU only says what is to be heard.

- The audio port is a ring of 8 blocks with 256 stereo frames (5.3 ms) at
  48 kHz. A thread (`ps3/sound/sound_out.cpp`) wakes up once per block, collects
  what the SPU has played and hands it the next job. The SPU
  (`ps3/sound/spu_mixer.c`) mixes straight into the port's block: up to 64
  voices, an 8-point filter for the pitch, a low-pass per voice, one reverb, a
  limiter. Volume changes are spread over a block, so that nothing clicks.
- `ps3/engine/ps3_sound.cpp` puts the engine's mixer and sample classes on top.
  ADPCM is decoded by the PPU when a sound is loaded; long sounds are streamed
  through a ring of 0.5 to 1 second.
- The game plays up to 32 sounds at once. `dark.cfg` asks for 8, which suited the
  sound cards of 1998; the audio options change it.

Measured on the console: 6-9 us per block for one voice, 70 us for the reverb,
560 us for 54 voices (10 % of one SPU), 15-45 us on the PPU. In the mission 4 to
6 sounds play at a time, 35-50 us per block, and no block came too late.

Sounds are still read from the hard disk in the game thread when they start,
which can cost a frame.

## Tools

| Script | Purpose |
| --- | --- |
| `tools/ps3/build.sh [target]` | builds into `build-ps3/` |
| `tools/ps3/rpcs3.sh [-t s] target` | runs a program in the RPCS3 emulator without a window |
| `tools/ps3/ps3.py run target` | uploads to the console, starts it, prints its log |
| `tools/ps3/console.py` | remote console: log and commands over TCP port 9460 |
| `tools/ps3/addr2line.sh target address...` | names the functions of a crash report |
| `tools/ps3/pctests/run.sh` | tests of the aim assist's arithmetic, on the PC |
| `tools/ps3/soundcheck.py folder` | checks the recordings `ps3_hwtest` makes of the mixer |

`tools/ps3/env.sh` explains the settings (toolchain folder, console address).

The emulator is good for finding errors early, not for speed: it is faster than
the console in most things and more forgiving in others. It is silent, and so is
the console when a test runs there (`ps3.py run`, except with `-s` or `-k`).

A running game takes commands over the remote console or with `-c`: pictures,
pad and stick movements, sound recordings (`ps3/engine/ps3_events.cpp`). Builds
with `DARK_TEST_COMMANDS` (on by default for the PS3) also bring the player to a place,
follow objects and send script messages (`ps3/engine/ps3_test.cpp`).

## State (2027-01-01)

**Runs on the console:** the training mission (`MISS1.MIS`) at 1920x1080 with
sound. Start room: 59.9 fps, 10.8 ms of work on the PPE and 7 ms on the RSX per
frame. Sword fight and archery in the yard: mostly 57-60 fps; single frames are
lost when textures or sounds are loaded. Movement, bow, aim assist and the
training's voices work; the menus with the D-pad have only been tried in the
emulator. This is still the engine's own drawing code behind a plain RSX backend.
The PPE needs about six times as long as the PC in the emulator, so the start of
`MISS2.MIS` (2.9-3.5 ms there) will probably miss 60 fps (estimate, not measured).

**Aim assist** (`src/dark/bowaim.h` the arithmetic, `bowaim.cpp` the engine's
side; settings `bow_aim_assist` 0..2 and `bow_aim_speed`): with the bow raised
the view is drawn to the middle of a target near it and stays there while the
target moves or the player walks past. Pushing the stick away loosens the hold. A
released arrow leaves in the direction that hits the middle, and in flight it is
still turned by up to 6 degrees if the target does not go on as it did. On the
console the arrows hit a standing target 0.00-0.04 ft and a fighting one
0.03-0.16 ft from the middle of the body (its radius is 1.1 ft). Each shot leaves
a line `[aim]` in the log.

**Errors of the engine fixed on the way**

- AIs walked in circles before their destination if the last piece of their path
  was hidden from the place they had reached beside it (`cAIPath::UpdateTargetEdge`).
  The sparring partner of the training mission never arrived. The unchanged engine
  does the same on the PC.

**Behaviour that looks like an error but is the engine's own:** a sword that hits
the player jerks the head in the direction of the blade (`weapreac.cpp`). If the
head bumps into the attacker while it does, the player is thrown several feet.

**Found out on the way**

- A fault on a retail console silently ends only the thread it happens in. There
  is no crash report.
- `lfs`, `lfd`, `stfs` and `stfd` end the thread at an address that is not a
  multiple of 4; integer accesses work everywhere. The emulator hides this.
  `PS3_BUILD=build-align tools/ps3/build.sh thief2` makes a build that prints
  such places. `MISS1.MIS` is clean. For `MISS2.MIS` this is **open**: that build
  ran out of memory before the level was shown. The RSX buffer in main memory
  (`kHostSize`, 64 MB) only needs 52 MB.
- Data files stay little-endian and are converted while loading
  (`h/diskorder.h`; `tools/ps3/disktables.py` makes the tables). The object
  database was compared with the PC version after loading.
- The engine is built with `-ffp-contract=off`, so that it rounds like the PC.

**Next**

1. An own world renderer (static vertex buffers, texture and lightmap in one
   pass, transform and lighting on the RSX), because the PPE is the narrow place.
2. Sounds and textures read ahead by a thread of their own instead of in the game
   thread.
3. Other missions, savegames, brightness, movies.
