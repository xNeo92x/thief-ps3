#pragma once

#include <stddef.h>
#include <types.h>

// Converts a 3D model that was just read from its file; see diskorder.h.
#ifdef DARK_BIG_ENDIAN
void ModelFromDisk(void* data, size_t size);
#else
inline void ModelFromDisk(void*, size_t) {}
#endif
