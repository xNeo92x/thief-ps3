// Finds memory that is allocated again and again but never freed. Only in builds
// with the CMake option PS3_FIND_LEAKS, which also lets the linker put these
// functions before the C library's (cmake/Ps3Port.cmake):
//
//   PS3_BUILD=build-leaks tools/ps3/build.sh thief2
//
// Every block is kept in a table together with the calls that led to it. The
// console command "!leaks" prints which of these places have grown since it was
// last called, "!leaks all" which hold the most; tools/ps3/leaks.py names the
// functions.

#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <sys/thread.h>

#include "ps3_base.h"

#define CALLS  7
#define BLOCK_BITS 20
#define BLOCKS (1u << BLOCK_BITS)
#define SITES  (1u << 14)

typedef struct
{
   uint32_t block;               // 0: free, 1: was used
   uint32_t size;
   uint32_t site;
} sBlock;

typedef struct
{
   uint32_t pc[CALLS];
   uint32_t count, bytes;
   uint32_t oldCount, oldBytes;  // at the last print
} sSite;

static sBlock s_blocks[BLOCKS];
static sSite  s_sites[SITES];
static uint32_t s_used, s_lost;
static volatile int s_lock;

extern void *__real_malloc(size_t size);
extern void *__real_calloc(size_t count, size_t size);
extern void *__real_realloc(void *block, size_t size);
extern void *__real_memalign(size_t align, size_t size);
extern void  __real_free(void *block);

static void Lock(void)
{
   while (__sync_lock_test_and_set(&s_lock, 1))
      sysThreadYield();
}

static void Unlock(void)
{
   __sync_lock_release(&s_lock);
}

static uint32_t Slot(uint32_t block)
{
   return (block * 2654435761u) >> (32 - BLOCK_BITS);
}

static __attribute__((noinline)) void Add(void *memory, size_t size)
{
   const uint32_t block = (uint32_t)(uintptr_t)memory;
   uint32_t pc[CALLS] = {0};
   const uint64_t *frame = __builtin_frame_address(0);
   if (!block)
      return;

   // The first two are this function and the one below that calls it.
   frame = (const uint64_t *)frame[0];
   for (int i = 0; i < CALLS && frame && frame[0]; i++)
   {
      frame = (const uint64_t *)frame[0];
      pc[i] = (uint32_t)frame[2];
   }
   uint32_t hash = 0;
   for (int i = 0; i < CALLS; i++)
      hash = (hash ^ pc[i]) * 16777619u;
   hash ^= hash >> 15;

   Lock();
   uint32_t site = hash % SITES;
   while (s_sites[site].pc[0] && memcmp(s_sites[site].pc, pc, sizeof pc))
      site = (site + 1) % SITES;
   memcpy(s_sites[site].pc, pc, sizeof pc);
   s_sites[site].count++;
   s_sites[site].bytes += size;

   if (s_used < BLOCKS - BLOCKS / 8)
   {
      uint32_t at = Slot(block);
      while (s_blocks[at].block > 1)
         at = (at + 1) % BLOCKS;
      s_blocks[at].block = block;
      s_blocks[at].size = size;
      s_blocks[at].site = site;
      s_used++;
   }
   else
      s_lost++;
   Unlock();
}

static void Remove(void *memory)
{
   const uint32_t block = (uint32_t)(uintptr_t)memory;
   if (!block)
      return;
   Lock();
   uint32_t at = Slot(block);
   for (uint32_t n = 0; n < BLOCKS && s_blocks[at].block; n++, at = (at + 1) % BLOCKS)
      if (s_blocks[at].block == block)
      {
         sSite *site = &s_sites[s_blocks[at].site];
         site->count--;
         site->bytes -= s_blocks[at].size;
         s_blocks[at].block = s_blocks[(at + 1) % BLOCKS].block ? 1 : 0;
         s_used--;
         break;
      }
   Unlock();
}

void *__wrap_malloc(size_t size)
{
   void *block = __real_malloc(size);
   Add(block, size);
   return block;
}

void *__wrap_calloc(size_t count, size_t size)
{
   void *block = __real_calloc(count, size);
   Add(block, count * size);
   return block;
}

void *__wrap_memalign(size_t align, size_t size)
{
   void *block = __real_memalign(align, size);
   Add(block, size);
   return block;
}

void *__wrap_realloc(void *old, size_t size)
{
   Remove(old);
   void *block = __real_realloc(old, size);
   Add(block, size);
   return block;
}

void __wrap_free(void *block)
{
   Remove(block);
   __real_free(block);
}

// Prints the places that have grown the most since the last call, or hold the
// most.
void Ps3PrintLeaks(int all)
{
   uint32_t bytes = 0, count = 0;
   for (uint32_t i = 0; i < SITES; i++)
   {
      bytes += s_sites[i].bytes;
      count += s_sites[i].count;
      if (all)
         s_sites[i].oldBytes = s_sites[i].oldCount = 0;
   }
   Ps3Log("[leaks] %u bytes in %u blocks (%u not in the table), %u bytes left\n", bytes, count, s_lost,
          Ps3FreeMemory());
   for (int n = 0; n < (all ? 60 : 24); n++)
   {
      sSite *best = NULL;
      int32_t most = 255;
      for (uint32_t i = 0; i < SITES; i++)
         if ((int32_t)(s_sites[i].bytes - s_sites[i].oldBytes) > most)
         {
            best = &s_sites[i];
            most = (int32_t)(best->bytes - best->oldBytes);
         }
      if (!best)
         break;
      char calls[CALLS * 10 + 1] = "";
      for (int i = 0; i < CALLS && best->pc[i]; i++)
         sprintf(calls + strlen(calls), " %x", best->pc[i]);
      Ps3Log("[leaks] +%d bytes, +%d blocks (now %u, %u):%s\n", most, (int)(best->count - best->oldCount),
             best->bytes, best->count, calls);
      best->oldBytes = best->bytes;
      best->oldCount = best->count;
   }
   for (uint32_t i = 0; i < SITES; i++)
   {
      s_sites[i].oldBytes = s_sites[i].bytes;
      s_sites[i].oldCount = s_sites[i].count;
   }
}
