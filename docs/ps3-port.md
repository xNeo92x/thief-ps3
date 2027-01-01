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
| Reading video memory from the PPU | 1,650-2,560 cycles per access: never |
| Writing video memory, single stores | 149 cycles |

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
- **Renderer.** Everything the level consists of lies in video memory from the start:
  geometry, lightmaps, textures, models. Objects and creatures are moved and lit by
  vertex programs, particles are turned into squares by the vertex fetch. See below.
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
  Main memory is large enough to keep a mission's data loaded, see below.

## The world renderer

`ps3/engine/ps3_world.c` (the engine's side) and `ps3_scene.cpp` (the RSX's side)
draw the level's polygons, the sky and the water. The engine still decides which
cells are visible (`portal_traverse_scene`) and in which order objects are drawn.

- **When a mission has been loaded**, all its polygons become triangles in video
  memory (28 bytes per vertex: place, texture and lightmap coordinates), all
  lightmaps one picture of 1024 texels' width, and all textures of the level are
  loaded. `MISS2.MIS` has 130,000 triangles and a lightmap picture of 1024x1888;
  that takes a quarter of a second and 15 MB.
- A cell's polygons with the same texture lie next to each other. One word of the
  command buffer draws such a run (at most 256 vertices).
- **Each frame** the PPE goes through the visible cells from front to back, collects
  the runs by texture and hands them over, which takes 0.1 ms on the console.
  Everything is drawn with the z test. The engine drew from back to front without it.
- The pixel program multiplies texture and lightmap, with 4x anisotropic filter.
- **Lights that flicker or are switched** change `portal_anim_light_intensity`, and
  the engine marks the cells. `ps3_light.c` adds the layers of their lightmaps with
  VMX and writes the sum into the picture. Lights that move do the same with the
  lightmaps the engine has calculated (`portlit.c`).
- **Sky:** first the polygons with the sky's texture mark their pixels in the stencil
  buffer and the depth, then a cube with the six sky pictures is drawn there.
- **Water** is drawn in its turn between the transparent objects.
- **Textures that move** over the world (flowing water) get the movement as two
  vectors in the vertex program.
- **Fog** is calculated per pixel. Behind a closed door everything is black, as in the
  engine.
- When the camera is in no cell, because the view has been pushed into a wall, the
  nearest one is drawn. The engine draws nothing then.
- The engine's own drawing stays in place for comparisons (`!world 0`).

**Depth.** The near plane is 0.1 units (the engine's was 1, with the depth of nearer
places clamped to 0). Two ways to get closer do not work on the RSX: with depth clamping
it drops triangles that reach behind the eye, and depth as floating point numbers is less
precise here and stops the early rejection of hidden pixels (16 hidden layers: 9 ms
instead of 1.9). So the depth buffer is divided (`Ps3RenderSetDepthLayer`): walls and
objects closer than 0.17 units are drawn into a layer of their own in front of the scene,
with a near plane at 0.002. Two more layers in front of it hold the weapon and the arm,
which the engine drew without a depth test over everything else.
`lgd3d_set_zbias` scales its offset with the near plane, so that objects keep the
distance from walls they had.

## Objects, creatures, particles

`ps3_model.c` and `ps3_particles.c` (the engine's side), `ps3_mesh.cpp` (the RSX's side).

- **When a mission has been loaded**, every model that occurs in it becomes triangles in
  video memory, with all its textures, all pictures of the moving ones and those that
  replace others (`objmodelPrepareAll`). `MISS1.MIS` takes 0.12 s for 136 textures,
  `MISS2.MIS` 0.25 s for 270. Nothing is loaded into video memory while playing.
- **Each frame** the PPE hands over one matrix per part of the model (doors, levers,
  limbs), up to 4 near and 8 distant lamps, colours and textures. The vertex program
  `model.vcg` moves the corners and calculates the light as `render/mlight.c` does,
  including materials that shine themselves. The skin between two limbs of a creature
  turns by a share of the limb's angle; each corner knows its share.
- **Which lamps reach an object** is decided by rays through the level. The engine sent
  one to each lamp whenever an object moved (1.1 ms per frame in the first room). For
  the picture there is now one test per object and frame, four if it moves, and all of
  them when it gets into another cell (`objGetDrawShadows`). The AI and the light gem
  still get exact values.
- **The HUD** uses the same path for compass, shields and the chosen things. The pictures
  in the shop are drawn by the engine's software renderer `g2`, which had never run on a
  big-endian machine: a pointer and an integer shared their memory.
- **Particles** (flames, smoke, sparks) are 16 bytes each. The vertex fetch repeats them
  for the four corners of a square (`rsxSetFrequencyDividerOperation`), and the pixel
  program draws the disc. Only the few kinds with pictures of their own (flies, lightning)
  go through the engine.
- **See-through objects** keep the engine's order, back to front. Objects at the same
  distance now stay in the order they were collected in; the library's sorting function
  changed it at will. An object that is see-through as a whole (`RenderAlpha`) first
  writes its depth, so that its back does not shine through its front.
- The engine's own drawing stays in place for comparisons (`!models 0`).

**Checked** with pictures from both renderers at the same place, the game's clock
stopped: 14-40 random places in each of the 17 missions in the emulator and 39 on the
console (`MISS1`, `MISS2`, `MISS4`, `MISS6`). Typically 96-99 % of the pixels have the
same value, and less than 1 % differ by more than 8 of 255 steps: edges of particles, the
weapon and the turning things in the HUD, which move on between the two pictures. Larger
differences were places where the test had put the camera into a wall. There the new
renderer shows more of the level.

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

## Main memory

The program itself takes 22 MB, which leaves 191 MB. In the training mission
130 MB of them stay free, on the console as well. The large pieces:

| What | Size |
| --- | --- |
| RSX commands and the data of three frames | 16 MB (a frame needed up to 240 KB of its 4 MB) |
| Samples of the sounds (`sound_out.cpp`) | 8 MB |
| Level (`wrloop.cpp`) | 4 MB |
| Names of the settings (`config.c`) | 3.3 MB |
| Canvases and their copies | 3 x 1 MB |
| Cache of the resources (`resman.cpp`) | at most 32 MB, 3-5 MB in the training mission |
| Memory of the script modules (`osm32bridge.cpp`) | grows in steps of 256 KB |

The first version ran out of memory after twelve minutes, although it played on.
Three things came together, and the emulator showed none of them in short runs:

- Every command of the controls left a copy of its text behind
  (`cIBVariableManager::Cmd`), about 120 per second.
- Every sound that started left its request and a reference to its data behind
  (`cResARQFulfiller`): the table's key was the address of the value instead of
  the value, so no request was ever found again.
- The samples, 100-570 KB per sound, came from the heap. The small blocks above
  settled in the gaps they left, the next sound did not fit any more, and the
  heap grew by 3.5 MB per minute. Now they have memory of their own.

`[frames]` in the log shows the size of the heap and how much of it is free in
how many pieces. To find a leak, build with `PS3_BUILD=build-leaks` and give the
command `!leaks` twice: the second list has the blocks that came since the first,
with the functions that asked for them (`tools/ps3/leaks.py LOG`). `!noise 60 900`
starts 900 sounds within a minute.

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
| `tools/ps3/leaks.py log` | names the functions in the lists of `!leaks` |
| `tools/ps3/checkfloats.py` | finds float accesses the console cannot do; `build.sh` runs it after linking |
| `PS3_BUILD=build-profile tools/ps3/build.sh thief2` | a build that measures the parts of a frame |

`tools/ps3/env.sh` explains the settings (toolchain folder, console address).

The emulator is good for finding errors early, not for speed: it is faster than
the console in most things and more forgiving in others. It is silent, and so is
the console when a test runs there (`ps3.py run`, except with `-s` or `-k`).

A running game takes commands over the remote console or with `-c`: pictures,
pad and stick movements, sound recordings (`ps3/engine/ps3_events.cpp`). Builds
with `DARK_TEST_COMMANDS` (on by default for the PS3) also bring the player to a place,
follow objects and send script messages (`ps3/engine/ps3_test.cpp`).

`!zones 5 0.05` in a `build-profile` build measures for 5 seconds and prints a tree of
all parts that took more than 0.05 ms per frame, with the mean and the longest frame
next to each other. The names are the engine's own Tracy zones
(`ps3/base/ps3_profile.h`, `ps3/profile/tracy`). `PS3_BUILD=build-profile` also makes
`ps3.py` and `rpcs3.sh` take that build.

To compare the renderers: `!cell 517976656 89 31` goes to a cell chosen by the number
(`!stand` to a place on the floor, `!visit 3 2` to the third creature), `!clock 0` stops the
game, `!shot new`, `!world 0`, `!models 0`, `!frames 3`, `!shot old`.

`[frames]` in the log counts the RSX's waiting for the PPE as its work. With `!gpu 1` the
RSX begins when a picture is complete, and the line shows what it really needs.

If no picture is finished for 15 seconds, a thread writes `[watch]` lines: the open
zones and the calls the engine is in (`ps3/base/ps3_watch.cpp`). After a minute the
program ends, so that the console does not have to be switched off.

## State (2027-01-01)

**Runs on the console:** all 17 missions load and run at 1920x1080 with sound. Only the
training mission has really been played there; the others have been visited at nine places
each. The way from the end of a mission over the debriefing, the briefing and the shop
into the next one works with the pad alone, and so do quick saving and loading (2-6 s).

Work per frame on the console with all renderers (in brackets: the engine's):

| Place | PPE | RSX |
| --- | --- | --- |
| `MISS1`, start room | 5.3-6.1 ms (10.5) | 3.5-4.2 ms (6.7) |
| `MISS1`, yard | 4.5 ms (8.2) | 3.3 ms (5.4) |
| `MISS2`, start | 11.2-12.3 ms (13.6) | 9.3 ms (10.1) |

Drawing now takes 1.9-3.1 ms of the PPE's time (the engine: 7-9 ms): which cells are
visible 0.5-0.7, objects 0.25-0.5, putting cells and objects in order 0.3, world 0.1-0.2,
HUD 0.5. The rest is the game itself.

Nine places in every mission (`!stand`, standing for 5 seconds). 122 of the 153 run at 57
fps or more:

| Mission | fps: median, lowest | PPE: mean, highest | longest frame |
| --- | --- | --- | --- |
| `MISS1` | 60, 56 | 4.4, 6.1 ms | 46 ms |
| `MISS2` | 60, 55 | 9.2, 12.0 ms | 133 ms |
| `MISS3` | 60, 51 | 10.0, 19.2 ms | 309 ms |
| `MISS4` | 60, 55 | 12.7, 18.0 ms | 140 ms |
| `MISS5` | 60, 58 | 9.5, 14.7 ms | 88 ms |
| `MISS6` | 60, 59 | 9.2, 13.4 ms | 45 ms |
| `MISS7` | 60, 58 | 11.2, 15.2 ms | 85 ms |
| `MISS9` | 60, 53 | 11.0, 18.8 ms | 115 ms |
| `MISS10` | 60, 58 | 7.7, 9.0 ms | 111 ms |
| `MISS11` | 60, 57 | 11.7, 14.6 ms | 118 ms |
| `MISS12` | 60, 55 | 12.7, 16.8 ms | 194 ms |
| `MISS13` | 59, 56 | 11.3, 16.8 ms | 102 ms |
| `MISS14` | 60, 56 | 10.7, 17.0 ms | 129 ms |
| `MISS15` | 60, 51 | 12.6, 19.8 ms | 64 ms |
| `MISS16` | 46, 27 | 22.5, 36.2 ms | 159 ms |
| `MISS17` | 60, 46 | 13.7, 21.9 ms | 114 ms |
| `MISS18` | 59, 50 | 15.3, 20.2 ms | 103 ms |

What is missing for 60 fps everywhere is not the renderer:

- **Creatures:** 0.17 ms each per frame for their animation, whether anyone sees them or
  not. `MISS16` has 70 of them: 12 ms.
- **Mission scripts:** in `MISS16` the script `HotPlateControl` takes 12 ms for one
  message and gets one in nearly every frame.
- **Sounds** are read from the disk and decoded in the game thread when they start. That
  makes most of the long frames (20-100 ms).

**Aim assist** (`src/dark/bowaim.h` the arithmetic, `bowaim.cpp` the engine's
side; settings `bow_aim_assist` 0..2 and `bow_aim_speed`):

- It knows living creatures only. Boards, dummies and torches get the arrow the
  player shoots; at the archery range it lands in the lower third of the sight.
- It aims with the bow's sight, the loop of wire, not with the middle of the
  view. The loop is 4.9 degrees below it (81 lines at 1080p), at every zoom.
- The sight goes to the middle of a creature's chest once: when the bow is raised
  towards it, or when the player moves the sight there and lets go of the stick.
- After that the view goes along with the creature, and where the player puts the
  sight, it stays. Pushed away, it lets go 3 degrees beside the body.
- Only the stick changes the sight's place on the creature. The blows of a sword
  and quick steps did that too at first: they shake head and view for some frames,
  and with each of them the sight ended up a little lower, after seven at the knees.
- A released arrow hits at the height the sight shows, and in flight it is still
  turned by up to 6 degrees if the creature does not go on as it did.

Each shot leaves a line `[aim]` in the log. On the console the arrows hit the
sparring partner 0.01-0.07 ft from the point meant, 23 ft away and in the sword
fight, and after the fight the sight was still 0.1 degrees from his chest's height.
In the emulator one shot was 0.5 ft off (23 ft away, the bow drawn by half, he turned).

**Errors of the engine fixed on the way**

- AIs walked in circles before their destination if the last piece of their path
  was hidden from the place they had reached beside it (`cAIPath::UpdateTargetEdge`).
  The sparring partner of the training mission never arrived. The unchanged engine
  does the same on the PC.
- A transparent object switched blending off for everything drawn after it: water was
  opaque when a flame was behind it (`rendobj.cpp`, `rq_render_queue`).
- A thing with a point as its shape that collided with more surfaces in one frame than the
  engine allows stayed in an endless loop (`phmodsph.cpp`, `CheckTerrainCollision`).
- A game saved after a start with `quickstart` could not be loaded: the mission loop did
  not know which mission was running (`drkmislp.cpp`, `MissionLoopEnterMission`).
- In the shop the pad could go to empty places, but not show or buy the things.

**Behaviour that looks like an error but is the engine's own:** a sword that hits
the player jerks the head in the direction of the blade (`weapreac.cpp`). If the
head bumps into the attacker while it does, the player is thrown several feet. The
warnings `ResolveCollisions: non-positive dt (nan)` at the start of a mission also
appear on the PC, in the same number.

**Found out on the way**

- A fault on a retail console silently ends only the thread it happens in. There
  is no crash report.
- `lfs`, `lfd`, `stfs` and `stfd` end the thread at an address that is not a
  multiple of 4; integer accesses work everywhere. The emulator hides this.
  `PS3_BUILD=build-align tools/ps3/build.sh thief2` makes a build that prints
  the places where the engine uses such pointers.
- **GCC makes unaligned float accesses itself**, for packed structures on the stack and
  even out of `memcpy(&value, pointer, 4)`. Saving a game ended the engine's thread that
  way. Files where this happens are compiled with `-mstrict-align` (`cmake/Ps3Port.cmake`).
  `tools/ps3/checkfloats.py` follows the stack addresses through the finished program and
  runs after every build; `checkfloats.py --notes BUILD` asks the compiler about every
  float access of every file.
- In video memory every access at an address that is not a multiple of its size ends
  the thread, integer ones too. `ps3_memory.c` keeps to that when it writes there
  (`ps3_hwtest`, command `align`).
- Data files stay little-endian and are converted while loading
  (`h/diskorder.h`; `tools/ps3/disktables.py` makes the tables). The object
  database was compared with the PC version after loading.
- The engine is built with `-ffp-contract=off`, so that it rounds like the PC.

**Next**

1. Animation of the creatures: on an SPU, and less often for those nobody sees.
2. Faster mission scripts.
3. Sounds read ahead by a thread of their own instead of in the game thread.
4. Loading a level (up to 18 s), brightness, movies.
