#include <altivec.h>
#include "ps3_numbers.h"

typedef vector unsigned short tNumbers;

// Where the first number is that the comparison has marked.
static inline int FirstMarked(vector bool short a, vector bool short b, vector bool short c, vector bool short d)
{
   union
   {
      vector bool char bytes[2];
      unsigned long long words[4];
   } marks;
   int i = 0;
   marks.bytes[0] = vec_pack(a, b);
   marks.bytes[1] = vec_pack(c, d);
   while (!marks.words[i])
      i++;
   return i * 8 + __builtin_clzll(marks.words[i]) / 8;
}

int Ps3FirstSmallest(const unsigned short *numbers, int count)
{
   const tNumbers *list = (const tNumbers *)numbers;
   const tNumbers *const end = list + (count + 31) / 32 * 4;
   tNumbers a = list[0], b = list[1], c = list[2], d = list[3];
   for (list += 4; list < end; list += 4)
   {
      a = vec_min(a, list[0]);
      b = vec_min(b, list[1]);
      c = vec_min(c, list[2]);
      d = vec_min(d, list[3]);
   }
   a = vec_min(vec_min(a, b), vec_min(c, d));
   a = vec_min(a, vec_sld(a, a, 8));
   a = vec_min(a, vec_sld(a, a, 4));
   a = vec_min(a, vec_sld(a, a, 2)); // in all eight places
   for (list = (const tNumbers *)numbers;; list += 4)
   {
      const vector bool short e = vec_cmpeq(list[0], a), f = vec_cmpeq(list[1], a);
      const vector bool short g = vec_cmpeq(list[2], a), h = vec_cmpeq(list[3], a);
      const vector bool short any = vec_or(vec_or(e, f), vec_or(g, h));
      if (vec_any_ne(any, vec_splat_s16(0)))
         return (int)((const unsigned short *)list - numbers) + FirstMarked(e, f, g, h);
   }
}

int Ps3FindNumber(const unsigned short *numbers, int count, unsigned short number)
{
   union
   {
      unsigned short number;
      tNumbers all;
   } wanted;
   const tNumbers *list = (const tNumbers *)numbers;
   const tNumbers *const end = list + (count + 31) / 32 * 4;
   wanted.number = number;
   const tNumbers all = vec_splat(wanted.all, 0);
   for (; list < end; list += 4)
   {
      const vector bool short e = vec_cmpeq(list[0], all), f = vec_cmpeq(list[1], all);
      const vector bool short g = vec_cmpeq(list[2], all), h = vec_cmpeq(list[3], all);
      const vector bool short any = vec_or(vec_or(e, f), vec_or(g, h));
      if (vec_any_ne(any, vec_splat_s16(0)))
      {
         const int at = (int)((const unsigned short *)list - numbers) + FirstMarked(e, f, g, h);
         return at < count ? at : count;
      }
   }
   return count;
}

void Ps3MoveNumbers(unsigned short *numbers, int from, int count, int by)
{
   static const unsigned short later[8][8] __attribute__((aligned(16))) = {
      {0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff},
      {0, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff},
      {0, 0, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff},
      {0, 0, 0, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff},
      {0, 0, 0, 0, 0xffff, 0xffff, 0xffff, 0xffff},
      {0, 0, 0, 0, 0, 0xffff, 0xffff, 0xffff},
      {0, 0, 0, 0, 0, 0, 0xffff, 0xffff},
      {0, 0, 0, 0, 0, 0, 0, 0xffff}};
   tNumbers *const list = (tNumbers *)numbers;
   const int first = (from + by) >> 3;
   if (from >= count)
      return;
   // What stands before the moved numbers in their first vector stays.
   const tNumbers before = list[first], moved = *(const tNumbers *)later[(from + by) & 7];
   int i;
   if (by > 0)
   {
      const int whole = (by + 7) >> 3;
      const vector unsigned char shift = vec_lvsl((whole * 8 - by) * 2, (const unsigned char *)0);
      for (i = (count + by - 1) >> 3; i >= first; i--)
         list[i] = vec_perm(list[i - whole], list[i - whole + 1], shift);
   }
   else
   {
      const int whole = -by >> 3, last = (count - 1) >> 3;
      const vector unsigned char shift = vec_lvsl((-by & 7) * 2, (const unsigned char *)0);
      for (i = first; i <= last; i++)
         list[i] = vec_perm(list[i + whole], list[i + whole + 1], shift);
   }
   list[first] = vec_sel(before, list[first], moved);
}
