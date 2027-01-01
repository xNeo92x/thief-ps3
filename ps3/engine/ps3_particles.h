// Draws groups of particles with the RSX.
#ifndef PS3_PARTICLES_H
#define PS3_PARTICLES_H

#include <lg.h>
#include <matrix.h>
#include <r3d.h>
#include <objtype.h>
#include <parttype.h>

#ifdef __cplusplus
extern "C" {
#endif

// "place": from the particles' places to the level; NULL if they are in the level.
// False: the engine has to draw the group itself.
BOOL Ps3ParticlesDraw(const ParticleGroup *pg, const mxs_trans *place);

#ifdef __cplusplus
}
#endif

#endif // PS3_PARTICLES_H
