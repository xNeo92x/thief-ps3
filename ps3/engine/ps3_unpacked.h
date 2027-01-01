// Archives whose files are kept unpacked in memory.
//
// Which motion a creature needs next is known only when it is needed, and the
// same is true for its model: a guard that draws his sword gets another one,
// with other textures. A script can show a text at any time, which needs a font.
// To read and unpack such a file takes up to 100 ms. So a thread unpacks all of
// them while the program starts.
#ifndef PS3_UNPACKED_H
#define PS3_UNPACKED_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Given an archive that has just been opened (file: see Ps3AheadFile): starts to
// unpack it if it is one of those.
void Ps3UnpackedOpen(int file, const char *path, uint64_t size);

// The data of the file whose local header is at this place in the archive. NULL:
// not there (yet). They stay where they are until the program ends.
const void *Ps3UnpackedFind(int file, uint32_t header, uint32_t size);

void Ps3UnpackedReport(void);

#ifdef __cplusplus
}
#endif

#endif // PS3_UNPACKED_H
