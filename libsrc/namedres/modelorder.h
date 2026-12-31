#pragma once

#include <stddef.h>
#include <types.h>

// Converts a 3D model from the form it has in its file (packed records in
// little-endian order) to the one in memory. Returns the size in memory; without
// a target it only calculates it. 0: this is not a model.
#ifdef DARK_BIG_ENDIAN
size_t ModelFromDisk(void* target, const void* source, size_t size);
#endif
