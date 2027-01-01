// $Header: x:/prj/tech/libsrc/lgd3d/RCS/texture.h 1.6 1998/02/02 12:52:06 KEVIN Exp $

#ifndef __TEXTURE_H
#define __TEXTURE_H

#include <darklimit.h>

#ifdef DARK_PLATFORM_PS3
// All textures of a level stay in video memory, those of the models included.
#define LGD3D_MAX_TEXTURES 4096
#else
#define LGD3D_MAX_TEXTURES DARK_LIMIT_RUNTIME_TERRAIN_TEXTURES
#endif

#endif
