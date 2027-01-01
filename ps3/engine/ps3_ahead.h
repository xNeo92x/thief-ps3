// Parts of the game's archives in memory.
//
// A seek of the hard disk takes longer than a frame. So a thread of its own
// reads what the game will need soon, and everything that is read from an
// archive or a mission's file stays in memory until the room is needed. The
// hooks of the C library (ps3_files_hook.c) take the data from here.
#ifndef PS3_AHEAD_H
#define PS3_AHEAD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void Ps3AheadInit(void);

// The number of an archive or of a mission's file, given its absolute path. -1: neither of them.
// A mission's file is read as a whole from now on.
int Ps3AheadFile(const char *path);

// Starts to read a part of an archive. Of a stream only the beginning has to be
// requested: what follows is read while the game takes the data out.
void Ps3AheadRequest(int file, uint64_t offset, uint32_t size, int stream);

// False while the part is still being read.
int Ps3AheadReady(int file, uint64_t offset, uint32_t size);

// Copies data to the game. If it is not there yet, the game waits for it.
// Returns the number of bytes, which may be less than asked for; 0: the end.
// -1: the disk does not answer.
long Ps3AheadRead(int file, uint64_t offset, void *data, size_t size);

uint64_t Ps3AheadSize(int file);

// Console command !disk: how much came from memory and how long the game had
// to wait. With 1 every wait is logged.
void Ps3AheadReport(const char *arguments);

#ifdef __cplusplus
}
#endif

#endif // PS3_AHEAD_H
