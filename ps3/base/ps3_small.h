// Small blocks of memory for the engine's thread, see ps3_small.cpp.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

// From now on the thread that calls this gets its small blocks here.
void Ps3SmallStart(void);
// Off: new blocks come from the C library. Those that are in use stay what they are.
void Ps3SmallUse(bool use);
// How many bytes the block has, for malloc_usable_size().
size_t Ps3BlockSize(const void *block);
// One line for the log
void Ps3SmallPrint(void);

#ifdef __cplusplus
}
#endif
