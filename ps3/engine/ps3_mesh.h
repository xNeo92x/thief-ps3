// Draws objects, creatures and the things in the HUD from data that lies in video
// memory: triangles whose parts are moved by matrices and lit in the vertex program.
// Also draws particles. The engine's side is ps3_model.c and ps3_particles.c.
#ifndef PS3_MESH_H
#define PS3_MESH_H

#include "ps3_scene.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
   float position[3];
   float part;      // 4 * its number
   float normal[3];
   float turn;      // share of the part's turn
   float uv[2];
   float glow;      // added to the light; -1 for what is not lit: always fully bright
   float place[3];  // where the light is measured: often the same for a whole face
} sPs3MeshVertex;

// A part: the rows of its matrix, then axis and angle of its turn.
typedef float tPs3MeshPart[4][4];
#define PS3_MESH_PARTS 96

typedef struct sPs3Mesh sPs3Mesh;
sPs3Mesh *Ps3MeshCreate(const sPs3MeshVertex *vertices, int vertexCount, const unsigned short *indices,
   int indexCount);
void Ps3MeshFree(sPs3Mesh *mesh);

// Up to 4 lamps near the object and 8 far away. Unused ones are dark.
typedef struct
{
   float ambient[3], glow; // glow: for the vertices that shine themselves
   float near[6][4];   // x, y, z, r, g, b of the lamps
   float far[2][6][4]; // x, y, z: direction divided by the distance
} sPs3MeshLight;

// The engine's canvas is a part of the screen for the things in the HUD.
typedef struct
{
   sPs3View view;   // for the canvas
   float canvas[4]; // left, top, width, height in the engine's pixels
   float clip[4];   // left, top, right, bottom
   float alpha;
   int blend, depthTest, depthWrite, wrap;
   int front; // over everything that is there
} sPs3MeshState;

typedef struct
{
   const void *texture; // of the render backend, NULL: none
   float color[3];
   unsigned first, count; // indices
   int cutout;            // the texture has holes
   float alpha;           // 0: the one of the state
} sPs3MeshGroup;

// False if nothing can be drawn now.
int Ps3MeshBegin(const sPs3MeshState *state);
// "scale" is NULL for models in their own size. "near": parts of it may be in front of
// the near plane, see ps3_scene.h.
void Ps3MeshDraw(const sPs3Mesh *mesh, const tPs3MeshPart *parts, int partCount, const float *scale,
   const sPs3MeshLight *light, const sPs3MeshGroup *groups, int count, int near);

// ---- Particles ----------------------------------------------------------------------

typedef struct
{
   float place[3];
   unsigned color; // 0xrrggbbaa
} sPs3Sprite;

// Discs that fade towards their edge, or squares.
typedef struct
{
   float rows[3][4]; // matrix from the places to the level
   float size;       // half of it in the engine's pixels, one foot away
   float smallest;   // half of the smallest size in the engine's pixels
   float alpha;      // factor for the alpha of the colors. Squares have the one of the state
   int square;
} sPs3SpriteGroup;

// Memory for the next call of Ps3MeshDrawSprites(), NULL if there is none.
sPs3Sprite *Ps3MeshAllocSprites(int count);
// False if nothing can be drawn now.
int Ps3MeshDrawSprites(const sPs3MeshState *state, const sPs3SpriteGroup *group, int count);

#ifdef __cplusplus
}
#endif

#endif // PS3_MESH_H
