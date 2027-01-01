// Adds the light of a flickering lamp to a lightmap, with VMX.
#include "ps3_scene.h"

#include <altivec.h>

void Ps3SceneAddLight(unsigned char *target, const unsigned char *source, int bytes, int intensity)
{
   // The high bytes of the products of the even and the odd bytes.
   static const vector unsigned char high = {0, 16, 2, 18, 4, 20, 6, 22, 8, 24, 10, 26, 12, 28, 14, 30};
   const vector unsigned char shift = vec_lvsl(0, source);
   union
   {
      unsigned char bytes[16];
      vector unsigned char all;
   } factor;
   int i;
   for (i = 0; i < 16; ++i)
      factor.bytes[i] = (unsigned char)intensity;
   for (i = 0; i < bytes; i += 16)
   {
      const int last = bytes - i < 16 ? bytes - i - 1 : 15; // nothing behind the source is read
      const vector unsigned char light =
         vec_perm(vec_ld(i, source), vec_ld(i + last, source), shift);
      const vector unsigned short even = vec_mule(light, factor.all), odd = vec_mulo(light, factor.all);
      vec_st(vec_adds(vec_ld(i, target), vec_perm((vector unsigned char)even, (vector unsigned char)odd, high)),
         i, target);
   }
}
