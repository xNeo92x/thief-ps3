# Thief Gold for PlayStation 3

A native PlayStation 3 port of the Dark Engine, made to run *Thief Gold* from
your own copy of the game.

**Status: work in progress.** All missions load and run on the console in 1920x1080 with
sound, mostly at 57-60 frames per second; a few places with many creatures are slower.
Only the training mission has really been played there so far. Movies are missing. See [docs/ps3-port.md](docs/ps3-port.md) for the design, the measurements and
the current state.

## Goals

- A fixed 1920x1080 picture in 16:9, at a steady 60 frames per second.
- A renderer, an audio mixer and file loading written for the PS3: static
  vertex buffers and shaders on the RSX, sound and other parallel work on the
  SPUs, both hardware threads of the PPE.
- The game behaves like the original. Only the technology underneath changes.
- Controls made for the DualShock 3, including bow handling as in current games
  (L2 raises the bow, R2 draws, letting go of R2 shoots) and an aim assist.

## What you need

- A PlayStation 3 that can start homebrew (custom firmware or HEN).
- Your own *Thief Gold* installation. **No game data is included here**, and
  none may be added to this repository.
- To build: Linux, CMake, Ninja, Bison and the
  [ps3dev](https://github.com/ps3dev/ps3dev) toolchain.

## Building

```sh
git submodule update --init 3rdparty/zlib 3rdparty/libpng 3rdparty/ogg \
  3rdparty/vorbis 3rdparty/squirrel 3rdparty/tracy
export PS3DEV=$HOME/ps3dev        # where the ps3dev toolchain is
tools/ps3/build.sh
```

## Where things are

| Folder | Content |
| --- | --- |
| `ps3/` | Everything written for the PS3: graphics, sound, input, files, tests |
| `tools/ps3/` | Build, upload, console and test scripts |
| `src/`, `libsrc/` | The Dark Engine |
| `docs/ps3-port.md` | Design, measurements, open points |

## Origin

The engine comes from [dima424658/darkengine](https://github.com/dima424658/darkengine)
(branch `ai-rework`, commit `2d6c131`), a restoration of the historical Dark
Engine sources for Windows, macOS, Linux and Android. Its own readme is kept in
[docs/upstream-readme.md](docs/upstream-readme.md).

This port is developed with AI coding assistance (Claude Code), directed and
tested on a real console by the repository owner.

## Legal

This is an unofficial, non-commercial preservation project. It is not affiliated
with or endorsed by the rights holders of *Thief* or of the Dark Engine, nor by
Sony. Parts of the engine come from historical source code that was never
released under an open-source license; see [LICENSE.md](LICENSE.md).
