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
- **The HUD** uses the same path for compass, shields and the chosen things. To set up a
  camera and lamps for each of its 20 models took 0.4 ms per frame, so that is kept for
  those that look as before (`Ps3ModelRepeat`), and so are the names below them. The pictures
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

## The game's logic

What is left of a frame after drawing belongs to the game itself. In missions with many
creatures that was not enough: at the start of `MISS16` it needed 36 ms. Most of that
went into the way things were done, not into what was done. The results are the same as
before, and where the engine's own way stays in the program, a command compares both.

- **Mission scripts** are x86 programs (`.osm`). The interpreter that came with the engine
  read and decoded every instruction each time it ran, which took about 1,000 cycles.
  `osm32core.cpp` decodes the code once, into operations of 16 bytes, keeps the program's
  registers in registers of the PPE and jumps from one operation to the next. Rare
  instructions are left to the old interpreter. With `!osm 2` both run every instruction
  and the results are compared: 163 million instructions in all 17 missions, none with a
  different result. The setting `osm_core` (0, 1 or 2) chooses the interpreter.
- **The first message of a script** (`BeginScript`) has to reach each script once. To be
  sure, the engine went through all objects with scripts, 1,500 in `MISS16`, whenever
  one object got or lost a metaproperty: 2.5 ms. Once all have had it, only the object
  that changes is looked at (`cScriptMan::SetObjScripts`). `!osm` counts scripts without it.
- **Inheritance.** Most properties of an object come from its archetype or a metaproperty,
  and the engine looks for them thousands of times per frame. It kept the last 1,024
  answers. `ps3_donors.cpp` has a table with every answer that has been asked for, and a
  change empties only the rows it concerns. `!donors` compares the tables with a search.
- **Ways of the creatures.** A guard who cannot get to the player looks for a way again
  in every frame, and each time twice. Where there is none, the search (A*) has to try
  every place he can get to. The engine kept those still to be looked at in a list all
  over the memory and went through all of it for every step, which took up to 50 ms in
  `MISS2`, for each guard. `ps3_paths.cpp` takes the same steps with the numbers next to
  each other, 32 at a time with VMX: 0.4 ms on average instead of 4.8. To find the cell
  that a place belongs to, it has a map of the level in squares of 8 feet instead of
  testing all 9,000 cells. `!paths test 300` compares both with 300 ways all over the
  level: the same ways, step by step, in all 17 missions. `!paths 2` does it while playing.
- **Animation.** For every joint of every creature the engine locked the motion's data,
  worked out the place of the joint's numbers and released the data again. Now one function
  takes all joints of a frame out in one go (`MotFrameCallback`): 0.07 ms per creature
  instead of 0.16. Creatures far away whose AI rests are not animated, as before.
- **Making and deleting objects.** An arrow that hits, a spark, a drop of blood: each is an
  object that is made and deleted again. To delete one, the engine looked for it in the
  tables of all 333 properties and 65 kinds of links, and then in the list of all objects
  from its beginning. `ps3_own.h` has a bit for every property of every object and two for
  every kind of link, so that nearly all tables can be left out; who asks for a property
  looks at the bit first, too. `!own` goes through all tables and looks for missing bits:
  none in all 17 missions. It also looks for each link from both of its ends.
  `!objects broadhead 50` makes and deletes 50 arrows: 0.84 and 0.52 ms each, before 1.02
  and 1.93; sparks 0.24 and 0.16, before 0.30 and 1.41.
- **Small blocks of memory.** In every frame of a fight the engine asks for 700 to 1,270
  blocks and gives them back, which took the C library 1.0-1.8 ms. `ps3_small.cpp` hands
  out blocks of up to 1 KB from pages that hold only one size: 0.14-0.25 ms.
- **Who hears a sound.** Every step of a creature is a sound. The engine sent each through
  all rooms within its reach and worked out the exact way to everybody there. Only then did
  it ask whether that creature had any use for it, and most have none: to them, most sounds
  mean nothing, and the others count within 23 to 45 feet, or three times that for good
  ears. Now it asks first (`cPropSndInst::MayNotice`; 49,000 creatures left out in two
  missions, none of them would have heard the sound), and a sound that means nothing to
  creatures only goes as far as the player. `ps3_rooms.cpp` has the rooms and their doors
  in one list, which makes the way through them 3 to 4 times as fast. `!rooms test 300`
  compares 300 sounds all over the level with the engine's way: the same rooms in the same
  order in all 17 missions.
- **Things that stay where they are.** The physics puts everything that could move in its
  place in every frame, and each time its cells, its room and its light were worked out
  again. `ObjPosUpdate` leaves alone what is already there. Torches and other animated
  things that nobody sees no longer tell everybody in every frame that they have changed.

## Files

The console's disk needs 13-16 ms to find something, as long as a frame.

- **The archives** (`.crf`) are read in blocks of 32 KB, which stay in 16 MB of memory
  (`ps3_ahead.cpp`). When a sound is to start, a thread fetches its blocks, and the
  sound starts as soon as they are there, usually in the next frame. Before, the game
  stood still meanwhile. Streams are read three blocks ahead. `!disk` tells how often
  the game still had to wait, `!disk 1` also for what.
- **Motions and models** (`motions.crf`, `mesh.crf`, `obj.crf`) are unpacked after the
  start by a thread that gets what the engine leaves of the PPE's two hardware threads
  (`ps3_unpacked.cpp`): 3,900 files, 30 MB, 2-6 s. What a creature does next is known only
  when it does it, and a guard who draws his sword gets another model with other textures.
  To read and unpack them then took 15-110 ms. Nearly half of what is in the two archives
  with the models was of use only to those who made them; it stays on the disk. The fonts
  and texts of the menus are unpacked as well: a script can show a message at any time.
- **Missions** (`.mis`, `DARK.GAM`) consist of up to 1,800 parts, which the engine reads in
  any order. They are fetched as a whole, half a megabyte at a time, as soon as the loading
  screen has opened them.
- **Saved games** are read and written through a window in memory (`ps3_vfile.cpp`). The
  engine goes to the end of each of the 30,000 values it has loaded, where it is anyway, and
  back to write the length of each one it has saved; with every seek the C library forgot its
  buffer or wrote it to the disk. Copies of all parts, kept for the sake of other versions of
  the engine, took up to 10 MB until the next mission; they are gone.
- **Lists while loading:** a game is loaded in four steps, and after each of them the engine
  entered all links again (11,700 in `MISS13`), with a search through all links of the object
  for each. Now it does so only when there are new ones. Whenever one of the 1,700 parts of
  the files was opened or closed, it looked through their records; now it compares numbers.
- **Timers of the mixer** run in the engine's thread. Each fade had a thread of its own,
  and to end that took 20-40 ms.

In `MISS9` the first picture of the mission now comes after 5.1 s (8.1 before). Quick loading
takes 4.3 s (9.1) there and quick saving 0.26 s (1.7). In `MISS13` the longest frame of a quick
load went from 7.8 to 3.1 s and that of a quick save from 3.0 to 0.74 s, in the measuring build.
1.9 of the 3.1 s go into objects, their properties and links.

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

Two recordings of 25 seconds in `MISS1` and `MISS2` (`!record`), walking and fighting, were
compared with the files of the sounds: nearly all of the 130 single sounds begin within a
block of their time. 120 have the right volume to 3 dB, most of them to 0.5; the others are
covered by louder ones or break off.

## Main memory

The program itself takes 22 MB, which leaves 191 MB. At least 45 MB of them stay free in
every mission (see the table below). The large pieces:

| What | Size |
| --- | --- |
| RSX commands and the data of three frames | 16 MB (a frame needed up to 240 KB of its 4 MB) |
| Samples of the sounds (`sound_out.cpp`) | 8 MB |
| Level (`wrloop.cpp`) | 4 MB |
| Names of the settings (`config.c`) | 3.3 MB |
| Canvases and their copies | 3 x 1 MB |
| Cache of the resources (`resman.cpp`) | at most 32 MB, 3-5 MB in the training mission |
| Motions and models, unpacked (`ps3_unpacked.cpp`) | 30 MB |
| Blocks of up to 1 KB (`ps3_small.cpp`) | 10-22 MB |
| Blocks of the archives (`ps3_ahead.cpp`) | 16 MB |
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
| `tools/ps3/rpcs3.sh [-t s] target` | runs a program in the RPCS3 emulator without a window; tests run on the console |
| `tools/ps3/ps3.py run target` | uploads to the console, starts it, prints its log (`-T` with the time of each line) |
| `tools/ps3/console.py` | remote console: log and commands over TCP port 9460 |
| `tools/ps3/addr2line.sh target address...` | names the functions of a crash report |
| `tools/ps3/pctests/run.sh` | tests of the aim assist's arithmetic, on the PC |
| `tools/ps3/soundcheck.py folder` | checks the recordings `ps3_hwtest` makes of the mixer |
| `tools/ps3/leaks.py log` | names the functions in the lists of `!leaks` |
| `tools/ps3/checkfloats.py` | finds float accesses the console cannot do; `build.sh` runs it after linking |
| `PS3_BUILD=build-profile tools/ps3/build.sh thief2` | a build that measures the parts of a frame |
| `PS3_BUILD=build-bounds …` | a build that prints every access beyond the end of an array (`ps3/base/ps3_checks.cpp`) |
| `PS3_BUILD=build-align …` | a build that prints every use of an unaligned pointer |
| `PS3_BUILD=build-leaks …` | a build that lists memory nobody frees (`!leaks`) |

`tools/ps3/env.sh` explains the settings (toolchain folder, console address).

Tests run on the console only. The emulator is faster in most things and more forgiving
in others, so what works there says little. A test on the console is silent, except with
`-s` or `-k` (`ps3.py run`).

A running game takes commands over the remote console or with `-c`: pictures,
pad and stick movements, sound recordings (`ps3/engine/ps3_events.cpp`). Builds
with `DARK_TEST_COMMANDS` (on by default for the PS3) also bring the player to a place,
follow objects and send script messages (`ps3/engine/ps3_test.cpp`).

`!zones 5 0.05` in a `build-profile` build measures for 5 seconds and prints a tree of
all parts that took more than 0.05 ms per frame, with the mean and the longest frame
next to each other, and how often memory and properties were asked for. The names are the
engine's own Tracy zones (`ps3/base/ps3_profile.h`, `ps3/profile/tracy`) and its timers
(`timings.h`). `PS3_BUILD=build-profile` also makes `ps3.py` take that build. `!hitches 25`
writes a line for every frame longer than 25 ms: the parts that took longer than they
usually do.

Where a part of the engine has a replacement, a command compares the two or turns the new
one off:

| Command | What it does |
| --- | --- |
| `!world 0`, `!models 0` | the engine's drawing |
| `!osm 2` | both script interpreters run every instruction |
| `!donors` | inheritance: the table against a search |
| `!own` | looks for properties and links without a bit in `ps3_own.h`, and for each link from both of its ends |
| `!paths test 300` | 300 ways of creatures; `!paths 0` the engine's search, 2 both |
| `!rooms test 300` | the ways of 300 sounds; `!rooms 0` the engine's |
| `!small 0` | small blocks from the C library |
| `!objects spark 50` | makes and deletes 50 objects and writes how long that took |

`!level 0.001` turns the output down by 60 dB, while `!record name 25` still records at the
normal level.

To compare the renderers: `!cell 517976656 89 31` goes to a cell chosen by the number
(`!stand` to a place on the floor, `!visit 3 2` to the third creature), `!clock 0` stops the
game, `!shot new`, `!world 0`, `!models 0`, `!frames 3`, `!shot old`.

`[frames]` in the log counts the RSX's waiting for the PPE as its work. With `!gpu 1` the
RSX begins when a picture is complete, and the line shows what it really needs.

If no picture is finished for 15 seconds, a thread writes `[watch]` lines: the open
zones and the calls the engine is in (`ps3/base/ps3_watch.cpp`). After a minute the
program ends, so that the console does not have to be switched off. An error that ends the
engine's thread leaves the same lines, and the program ends at once.

## State (2027-01-02)

**Runs on the console:** all 17 missions load and run at 1920x1080 with sound. Only the
training mission has really been played there; the others have been visited at nine places
each. The way from the end of a mission over the debriefing, the briefing and the shop
into the next one works with the pad alone, and so do quick saving and loading.
The hints of the training mission name the buttons of the pad.

Work per frame on the console in the measuring build (in brackets: with the engine's own
drawing):

| Place | PPE: drawing | PPE: everything | RSX |
| --- | --- | --- | --- |
| `MISS1`, start room | 1.9 ms (6.3) | 5.0 ms (8.6) | 3.3 ms (5.4) |
| `MISS1`, yard | 1.5 ms (5.3) | 3.6 ms (7.2) | 2.9 ms (4.8) |
| `MISS2`, start | 2.6 ms (7.2) | 8.6 ms (11.1) | 6.5 ms (7.8) |

Of the 1.9 ms in the start room, 0.7 are for finding out which cells are visible, 0.3 for
objects, 0.3 for putting cells and objects in order, 0.1 for the world and 0.2 for the HUD.

Nine places in every mission (`!stand`), 2.5 seconds each in the finished game: all 153 run
at 60 fps. In brackets: before the work on the game's logic and the files, when 122 of them
reached 57 fps and the slowest 27.

| Mission | fps: median, lowest | PPE: mean, highest | longest frame | memory free |
| --- | --- | --- | --- | --- |
| `MISS1` | 60, 60 (60, 56) | 3.2, 4.3 ms (4.4, 6.1) | 7 ms (46) | 83 MB |
| `MISS2` | 60, 60 (60, 55) | 5.9, 7.2 ms (9.2, 12.0) | 11 ms (133) | 60 MB |
| `MISS3` | 60, 60 (60, 51) | 4.2, 9.4 ms (10.0, 19.2) | 14 ms (309) | 45 MB |
| `MISS4` | 60, 60 (60, 55) | 7.4, 10.8 ms (12.7, 18.0) | 20 ms (140) | 62 MB |
| `MISS5` | 60, 60 (60, 58) | 5.9, 9.0 ms (9.5, 14.7) | 14 ms (88) | 57 MB |
| `MISS6` | 60, 60 (60, 59) | 5.7, 8.4 ms (9.2, 13.4) | 17 ms (45) | 56 MB |
| `MISS7` | 60, 60 (60, 58) | 7.3, 9.6 ms (11.2, 15.2) | 13 ms (85) | 55 MB |
| `MISS9` | 60, 60 (60, 53) | 7.6, 12.8 ms (11.0, 18.8) | 21 ms (115) | 54 MB |
| `MISS10` | 60, 60 (60, 58) | 5.0, 6.1 ms (7.7, 9.0) | 10 ms (111) | 72 MB |
| `MISS11` | 60, 60 (60, 57) | 6.7, 8.3 ms (11.7, 14.6) | 13 ms (118) | 66 MB |
| `MISS12` | 60, 60 (60, 55) | 7.6, 10.2 ms (12.7, 16.8) | 17 ms (194) | 71 MB |
| `MISS13` | 60, 60 (59, 56) | 7.3, 10.8 ms (11.3, 16.8) | 25 ms (102) | 48 MB |
| `MISS14` | 60, 60 (60, 56) | 6.7, 10.7 ms (10.7, 17.0) | 14 ms (129) | 68 MB |
| `MISS15` | 60, 60 (60, 51) | 7.3, 11.1 ms (12.6, 19.8) | 35 ms (64) | 53 MB |
| `MISS16` | 60, 60 (46, 27) | 10.3, 15.4 ms (22.5, 36.2) | 23 ms (159) | 53 MB |
| `MISS17` | 60, 60 (60, 46) | 7.7, 11.3 ms (13.7, 21.9) | 26 ms (114) | 46 MB |
| `MISS18` | 60, 60 (59, 50) | 8.5, 13.5 ms (15.3, 20.2) | 17 ms (103) | 60 MB |

**Longer frames** are rare now, and a single one does not show. Frames of more than 25 ms
in the measuring build:

- Twelve fights with the sword: none in `MISS2` (24 before, the longest 172 ms), 1 in
  `MISS13` (34) and 3 in `MISS16` (17).
- A walk, five places and five fights in each of `MISS6`, 7, 9-12, 14, 15, 17 and 18: 12
  together, the longest 37 ms. Five of them are in `MISS15`, where a script checks all
  goals of the mission at once.
- Each of the 15 tools used twice in `MISS2`: 4, the longest 29 ms.

**Loading and saving** in the finished game (before in brackets): from the begin of
loading to the first picture 5.1 s in `MISS9` (8.1) and 3.2 s in `MISS1` (4.3), a quick load
in `MISS9` 4.3 s (9.1). A quick save there stops the game for 0.26 s (1.7).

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
- How far a place is from the edge of a cell was calculated with a height that nobody had
  set, so the way to a place beside the cells could change by a step
  (`aipthfnd.cpp`, `CellDistToPoint`).
- A transparent object switched blending off for everything drawn after it: water was
  opaque when a flame was behind it (`rendobj.cpp`, `rq_render_queue`).
- A thing with a point as its shape that collided with more surfaces in one frame than the
  engine allows stayed in an endless loop (`phmodsph.cpp`, `CheckTerrainCollision`).
- Four creatures at most should look and listen in the same frame, but each filled up the
  budget again before it took from it: 70 in one frame in `MISS16`. Now it is eight, and a
  group that looks at each other goes on in the next frame (`aibassns.cpp`).
- A game saved after a start with `quickstart` could not be loaded: the mission loop did
  not know which mission was running (`drkmislp.cpp`, `MissionLoopEnterMission`).
- In the shop the pad could go to empty places, but not show or buy the things.
- A creature whose script names no known speed ended the game: the search went on beyond
  the table of the six speeds (`aiman.cpp`, `AIGetSpeedFromName`). In `MISS15` that
  happened a few steps from the start. On the PC the memory behind the table is harmless.
- `build-bounds` has run in `MISS1` to `MISS6` so far and led to four more tables with this
  kind of error. Each start of a mission wrote a byte 64 KB behind the colours that a change
  of contrast leaves alone (`cpal.c`), each change of the sound of the surroundings wrote in
  front of its table (`ambient.c`), and what creatures say (`aisound.cpp`) and their gestures
  (`aibasbhv.cpp`) were searched beyond the end.

**Behaviour that looks like an error but is the engine's own:** a sword that hits
the player jerks the head in the direction of the blade (`weapreac.cpp`). If the
head bumps into the attacker while it does, the player is thrown several feet. The
warnings `ResolveCollisions: non-positive dt (nan)` at the start of a mission also
appear on the PC, in the same number.

**Found out on the way**

- To destroy an `lwmutex` while a thread still waits for a condition that belongs to it
  never returns. The destructor of a global lock did that at the end of the program: the
  last picture stood still for 20 seconds. Locks live until the process ends.
- A fault on a retail console silently ends only the thread it happens in. The system
  gives no report and takes the thread's stack back. So the engine runs on a stack of our
  own: `ps3_watch.cpp` notices the end of its thread and logs the calls it finds there
  (`!crash` tries it out).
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

1. The list of saved games with the pad.
2. Brightness, movies.
