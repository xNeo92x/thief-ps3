// memcpy and memset for the PPU. The C library's versions move at most eight
// bytes at a time (386 MB/s from memory to memory, measured on the console).
#include <altivec.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define LINE 128
// Lines are fetched this far ahead, and destination lines are created without
// reading them.
#define FETCH_AHEAD 1024
// Video memory is not cached: no lines can be created there, and a store whose
// address is not a multiple of its size ends the thread (not in the emulator).
#define IN_VIDEO_MEMORY(p) ((uintptr_t)(p) >> 28 == 0xc)

typedef uint64_t __attribute__((may_alias, aligned(1))) u64a;
typedef uint32_t __attribute__((may_alias, aligned(1))) u32a;
typedef uint16_t __attribute__((may_alias, aligned(1))) u16a;
typedef vector unsigned char vec;

static inline void CopySmall(uint8_t *d, const uint8_t *s, size_t size)
{
   if (size & 16)
   {
      ((u64a *)d)[0] = ((const u64a *)s)[0];
      ((u64a *)d)[1] = ((const u64a *)s)[1];
      d += 16;
      s += 16;
   }
   if (size & 8)
   {
      *(u64a *)d = *(const u64a *)s;
      d += 8;
      s += 8;
   }
   if (size & 4)
   {
      *(u32a *)d = *(const u32a *)s;
      d += 4;
      s += 4;
   }
   if (size & 2)
   {
      *(u16a *)d = *(const u16a *)s;
      d += 2;
      s += 2;
   }
   if (size & 1)
      *d = *s;
}

// Up to the next multiple of 16, every store at a multiple of its size.
static inline void CopyHead(uint8_t *d, const uint8_t *s, size_t size)
{
   if (size & 1)
      *d++ = *s++;
   if (size & 2)
   {
      *(u16a *)d = *(const u16a *)s;
      d += 2;
      s += 2;
   }
   if (size & 4)
   {
      *(u32a *)d = *(const u32a *)s;
      d += 4;
      s += 4;
   }
   if (size & 8)
      *(u64a *)d = *(const u64a *)s;
}

static void CopySmallToVideo(uint8_t *d, const uint8_t *s, size_t size)
{
   for (; size && (uintptr_t)d & 3; --size)
      *d++ = *s++;
   for (; size >= 4; size -= 4, d += 4, s += 4)
      *(u32a *)d = *(const u32a *)s;
   for (; size; --size)
      *d++ = *s++;
}

void *memcpy(void *restrict destination, const void *restrict source, size_t size)
{
   uint8_t *d = (uint8_t *)destination;
   const uint8_t *s = (const uint8_t *)source;
   if (size < 32)
   {
      if (IN_VIDEO_MEMORY(d))
         CopySmallToVideo(d, s, size);
      else
         CopySmall(d, s, size);
      return destination;
   }
   // Overlapping blocks work with the PC's memcpy, and creating destination
   // lines would destroy the source.
   if ((uintptr_t)d - (uintptr_t)s < size || (uintptr_t)s - (uintptr_t)d < size)
      return memmove(destination, source, size);
   const size_t head = -(uintptr_t)d & 15;
   if (head)
   {
      CopyHead(d, s, head);
      d += head;
      s += head;
      size -= head;
   }

   const vec shift = vec_lvsl(0, s);
   const int cached = !IN_VIDEO_MEMORY(d);
   if (size >= 1024)
   {
      while ((uintptr_t)d & (LINE - 1))
      {
         vec_st(vec_perm(vec_ld(0, s), vec_ld(15, s), shift), 0, d);
         d += 16;
         s += 16;
         size -= 16;
      }
      const int aligned = ((uintptr_t)s & 15) == 0;
      while (size >= LINE)
      {
         vec v0, v1, v2, v3, v4, v5, v6, v7;
         if (size > FETCH_AHEAD)
            __builtin_prefetch(s + FETCH_AHEAD);
         if (cached)
            __asm__ volatile("dcbz 0,%0" : : "r"(d) : "memory");
         if (aligned)
         {
            v0 = vec_ld(0, s);
            v1 = vec_ld(16, s);
            v2 = vec_ld(32, s);
            v3 = vec_ld(48, s);
            v4 = vec_ld(64, s);
            v5 = vec_ld(80, s);
            v6 = vec_ld(96, s);
            v7 = vec_ld(112, s);
         }
         else
         {
            const vec a = vec_ld(0, s), b = vec_ld(16, s), c = vec_ld(32, s), e = vec_ld(48, s);
            const vec f = vec_ld(64, s), g = vec_ld(80, s), h = vec_ld(96, s), i = vec_ld(112, s);
            v0 = vec_perm(a, b, shift);
            v1 = vec_perm(b, c, shift);
            v2 = vec_perm(c, e, shift);
            v3 = vec_perm(e, f, shift);
            v4 = vec_perm(f, g, shift);
            v5 = vec_perm(g, h, shift);
            v6 = vec_perm(h, i, shift);
            v7 = vec_perm(i, vec_ld(127, s), shift);
         }
         vec_st(v0, 0, d);
         vec_st(v1, 16, d);
         vec_st(v2, 32, d);
         vec_st(v3, 48, d);
         vec_st(v4, 64, d);
         vec_st(v5, 80, d);
         vec_st(v6, 96, d);
         vec_st(v7, 112, d);
         d += LINE;
         s += LINE;
         size -= LINE;
      }
   }
   while (size >= 16)
   {
      vec_st(vec_perm(vec_ld(0, s), vec_ld(15, s), shift), 0, d);
      d += 16;
      s += 16;
      size -= 16;
   }
   CopySmall(d, s, size);
   return destination;
}

void *memset(void *destination, int value, size_t size)
{
   uint8_t *d = (uint8_t *)destination;
   const uint64_t pattern = (uint64_t)(value & 255) * 0x0101010101010101ull;
   if (size >= 32)
   {
      while ((uintptr_t)d & 15)
      {
         *d++ = (uint8_t)value;
         --size;
      }
      union
      {
         uint64_t words[2];
         vec vector;
      } fill;
      fill.words[0] = fill.words[1] = pattern;
      const vec v = fill.vector;
      const int cached = !IN_VIDEO_MEMORY(d);
      if (size >= 512)
      {
         while ((uintptr_t)d & (LINE - 1))
         {
            vec_st(v, 0, d);
            d += 16;
            size -= 16;
         }
         if (cached && !(value & 255))
            for (; size >= LINE; d += LINE, size -= LINE)
               __asm__ volatile("dcbz 0,%0" : : "r"(d) : "memory");
         for (; size >= LINE; d += LINE, size -= LINE)
         {
            if (cached)
               __asm__ volatile("dcbz 0,%0" : : "r"(d) : "memory");
            vec_st(v, 0, d);
            vec_st(v, 16, d);
            vec_st(v, 32, d);
            vec_st(v, 48, d);
            vec_st(v, 64, d);
            vec_st(v, 80, d);
            vec_st(v, 96, d);
            vec_st(v, 112, d);
         }
      }
      for (; size >= 16; d += 16, size -= 16)
         vec_st(v, 0, d);
   }
   if (!((uintptr_t)d & 7) || !IN_VIDEO_MEMORY(d))
      for (; size >= 8; d += 8, size -= 8)
         *(u64a *)d = pattern;
   for (; size; --size)
      *d++ = (uint8_t)value;
   return destination;
}
