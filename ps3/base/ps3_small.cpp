// Small blocks of memory for the engine's thread.
//
// The engine asks for 700 to 1,300 blocks per frame and gives them back, nearly all
// of them smaller than 1 KB. In the C library a block and its return take more than a
// microsecond: a lock, and lists that lead all over the memory.
//
// Here memory is divided into pages of 16 KB with blocks of one size each, and every
// size has a list of its free blocks. What was given back last is used first, it is
// still in the cache. Only the engine's thread gets blocks from here, so there is
// nothing to lock. Blocks that other threads give back go through a list of their own.
//
// The linker puts the functions below in front of the C library's (cmake/Ps3Port.cmake).
#include "ps3_small.h"

#include "ps3_base.h"
#include "ps3_profile.h"

#include <malloc.h>
#include <stdint.h>
#include <string.h>

#ifdef PS3_FIND_LEAKS

// There ps3_leaks.c stands in front of the C library.
void Ps3SmallStart(void) {}
void Ps3SmallUse(bool) {}
void Ps3SmallPrint(void) {}

size_t Ps3BlockSize(const void *block)
{
   return malloc_usable_size((void *)block);
}

#else

extern "C"
{
void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *block, size_t size);
void *__real_memalign(size_t align, size_t size);
void __real_free(void *block);
}

namespace
{

constexpr size_t kLargest = 1024;
constexpr unsigned kPageBits = 14, kPage = 1u << kPageBits, kChunk = 1024 * 1024;
// In steps of 16 bytes up to 256 and of 64 above. 0 is for memory of the C library.
constexpr unsigned kFine = 16, kSizes = 1 + kFine + (kLargest - 256) / 64;

struct sFree
{
   sFree *next;
};

// The size of the blocks in each page of the address space, which has 32 bits
uint8_t s_size[1u << (32 - kPageBits)];

sFree *s_free[kSizes];
uint8_t *s_fresh[kSizes], *s_freshEnd[kSizes]; // the rest of the newest page
uint8_t *s_chunk, *s_chunkEnd;
unsigned s_pages[kSizes];
sFree *s_others; // given back by other threads
uintptr_t s_engine;
bool s_use = true;

inline uintptr_t Thread()
{
   register uintptr_t thread __asm__("r13");
   __asm__("" : "=r"(thread));
   return thread;
}

inline unsigned Index(size_t size)
{
   return size <= 256 ? (unsigned)((size + 15) >> 4) : kFine + (unsigned)((size - 256 + 63) >> 6);
}

inline size_t Bytes(unsigned index)
{
   return index <= kFine ? index * 16 : 256 + (index - kFine) * 64;
}

inline uint8_t &PageSize(const void *block)
{
   return s_size[(uint32_t)(uintptr_t)block >> kPageBits];
}

void *NewBlock(unsigned index) __attribute__((noinline));

// The list is empty.
void *NewBlock(unsigned index)
{
   if (s_others)
   {
      sFree *block = __atomic_exchange_n(&s_others, (sFree *)NULL, __ATOMIC_ACQUIRE);
      while (block)
      {
         sFree *const next = block->next;
         const unsigned at = PageSize(block);
         block->next = s_free[at];
         s_free[at] = block;
         block = next;
      }
      if (sFree *const found = s_free[index])
      {
         s_free[index] = found->next;
         return found;
      }
   }
   const size_t bytes = Bytes(index);
   if (s_fresh[index] + bytes > s_freshEnd[index])
   {
      if (s_chunk == s_chunkEnd)
      {
         uint8_t *const chunk = (uint8_t *)__real_memalign(kPage, kChunk);
         if (!chunk)
            return __real_malloc(bytes);
         s_chunk = chunk;
         s_chunkEnd = chunk + kChunk;
      }
      s_fresh[index] = s_chunk;
      s_freshEnd[index] = s_chunk += kPage;
      PageSize(s_fresh[index]) = (uint8_t)index;
      ++s_pages[index];
   }
   uint8_t *const block = s_fresh[index];
   s_fresh[index] = block + bytes;
   return block;
}

inline void *Malloc(size_t size)
{
   // A size of 0 is a case for the C library.
   if (size - 1 >= kLargest || Thread() != s_engine || !s_use)
      return __real_malloc(size);
   const unsigned index = Index(size);
   sFree *const block = s_free[index];
   if (!block)
      return NewBlock(index);
   s_free[index] = block->next;
   return block;
}

inline void Free(void *memory)
{
   const unsigned index = PageSize(memory);
   if (!index)
   {
      __real_free(memory);
      return;
   }
   sFree *const block = (sFree *)memory;
   if (Thread() == s_engine)
   {
      block->next = s_free[index];
      s_free[index] = block;
      return;
   }
   sFree *others = __atomic_load_n(&s_others, __ATOMIC_RELAXED);
   do
      block->next = others;
   while (!__atomic_compare_exchange_n(&s_others, &others, block, true, __ATOMIC_RELEASE, __ATOMIC_RELAXED));
}

void *Realloc(void *old, size_t size)
{
   if (!old)
      return Malloc(size);
   const unsigned index = PageSize(old);
   if (!index)
      return __real_realloc(old, size);
   const size_t bytes = Bytes(index);
   if (size <= bytes)
      return old;
   void *const block = Malloc(size);
   if (block)
   {
      memcpy(block, old, bytes);
      Free(old);
   }
   return block;
}

} // namespace

void Ps3SmallStart(void)
{
   s_engine = Thread();
}

void Ps3SmallUse(bool use)
{
   s_use = use;
}

size_t Ps3BlockSize(const void *block)
{
   const unsigned index = PageSize(block);
   return index ? Bytes(index) : malloc_usable_size((void *)block);
}

void Ps3SmallPrint(void)
{
   size_t all = 0, unused = 0;
   for (unsigned i = 1; i < kSizes; ++i)
   {
      all += (size_t)s_pages[i] * kPage;
      size_t blocks = 0;
      for (const sFree *block = s_free[i]; block; block = block->next)
         ++blocks;
      unused += blocks * Bytes(i) + (s_freshEnd[i] - s_fresh[i]);
   }
   Ps3Log("[memory] small blocks: %.1f MB, %.1f of it free%s\n", all / 1048576.0f, unused / 1048576.0f,
      s_use ? "" : ", not used any more");
}

extern "C"
{

void *__wrap_malloc(size_t size)
{
   PS3_MEMORY_BEGIN();
   void *const block = Malloc(size);
   PS3_MEMORY_GIVEN(size);
   return block;
}

void *__wrap_calloc(size_t count, size_t size)
{
   PS3_MEMORY_BEGIN();
   void *block;
   if (count <= kLargest && size <= kLargest && count * size - 1 < kLargest)
   {
      if ((block = Malloc(count * size)) != NULL)
         memset(block, 0, count * size);
   }
   else
      block = __real_calloc(count, size);
   PS3_MEMORY_GIVEN(count * size);
   return block;
}

void *__wrap_realloc(void *old, size_t size)
{
   PS3_MEMORY_BEGIN();
   void *const block = Realloc(old, size);
   PS3_MEMORY_GIVEN(size);
   return block;
}

void *__wrap_memalign(size_t align, size_t size)
{
   PS3_MEMORY_BEGIN();
   void *const block = align <= 16 ? Malloc(size) : __real_memalign(align, size);
   PS3_MEMORY_GIVEN(size);
   return block;
}

void __wrap_free(void *block)
{
   PS3_MEMORY_BEGIN();
   Free(block);
   PS3_MEMORY_FREED(block);
}

} // extern "C"

#endif // PS3_FIND_LEAKS
