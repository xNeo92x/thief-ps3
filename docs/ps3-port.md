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
  canvas (menus, HUD) keeps its logical size and is scaled by the RSX.
- **Flips** are commands in the RSX's command buffer. Requesting them from the
  vblank handler gave 30 fps on the console: a request made in the vblank only
  takes effect in the next one.
- **Sound** is mixed on an SPU.
- **Memory.** Textures, lightmaps, buffers and geometry live in video memory.
  Main memory is large enough to keep a mission's data loaded.

## Tools

| Script | Purpose |
| --- | --- |
| `tools/ps3/build.sh [target]` | builds into `build-ps3/` |
| `tools/ps3/rpcs3.sh [-t s] target` | runs a program in the RPCS3 emulator without a window |
| `tools/ps3/ps3.py run target` | uploads to the console, starts it, prints its log |
| `tools/ps3/console.py` | remote console: log and commands over TCP port 9460 |
| `tools/ps3/addr2line.sh target address...` | names the functions of a crash report |

`tools/ps3/env.sh` explains the settings (toolchain folder, console address).

The emulator is good for finding errors early, not for speed: it is faster than
the console in most things and more forgiving in others.
