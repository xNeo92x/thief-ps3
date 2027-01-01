// $Header: x:/prj/tech/libsrc/g2/RCS/plyrast.h 1.1 1996/10/31 15:38:04 KEVIN Exp $
// Polygon raster structure.

#ifndef __PLYRAST_H
#define __PLYRAST_H

#include <fix.h>

// The place of a scanline: an address, or a number for functions that draw whole
// lines. Loops step on with p in both cases, so y has to be its lower half.
#ifdef DARK_BIG_ENDIAN
#define G2_SCANLINE union { uchar *p; struct { int y_pad[sizeof(uchar *) / sizeof(int) - 1]; int y; }; }
#else
#define G2_SCANLINE union { uchar *p; int y; }
#endif

typedef struct g2s_raster {
   G2_SCANLINE;
   int x;
   int n;
   union {
      fix coord[32];
      struct {
         fix i,u,v,h,d;
      };
   };
} g2s_raster;

#endif
