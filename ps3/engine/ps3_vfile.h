// The file of a mission or of a saved game, as its reader (buftagf.cpp) wants it.
//
// The engine goes to the end of each of the 30,000 values it has loaded, where it
// is anyway, and back to write the length of each one it has saved. With every
// seek the C library forgets its buffer or writes it to the disk. Here a seek only
// changes a number: the data are in a window in memory.
#ifndef PS3_VFILE_H
#define PS3_VFILE_H

#include <stddef.h>
#include <stdint.h>

struct VFILE
{
   int descriptor;
   bool writes;
   uint8_t *window;
   uint64_t start;  // of the window in the file
   uint32_t bytes;  // in the window
   uint32_t wanted; // how much was read at once the last time
   uint64_t at;     // where the next byte comes from or goes to
   uint64_t length;
};

// mode: "rb" or "wb"
VFILE *vfopen(const char *path, const char *mode);
int vfclose(VFILE *file);
size_t vfread(void *to, size_t size, size_t count, VFILE *file);
size_t vfwrite(const void *from, size_t size, size_t count, VFILE *file);
int vfseek64(VFILE *file, int64_t offset, int from);

inline int vfseek(VFILE *file, long offset, int from)
{
   return vfseek64(file, offset, from);
}

inline int64_t vftell64(const VFILE *file)
{
   return (int64_t)file->at;
}

inline long vftell(const VFILE *file)
{
   return (long)file->at;
}

#endif // PS3_VFILE_H
