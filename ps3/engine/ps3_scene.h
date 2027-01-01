// Draws the world from data that lies in video memory: triangles, lightmaps and
// the sky. The engine's side, which knows the level, is ps3_world.c.
#ifndef PS3_SCENE_H
#define PS3_SCENE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
   float position[3];
   float uv[2];    // 1 is 64 texels
   float light[2]; // place in the picture with all lightmaps
} sPs3WorldVertex;

// The camera. "right" and "up" contain the scale of the projection.
typedef struct
{
   float position[3];
   float right[3], up[3], forward[3];
   float depthScale, depthOffset; // depth = scale - offset / distance
   float fogColor[3];
   float fogDistance;
} sPs3View;

typedef struct
{
   void *texture; // of the render backend, NULL: black
   float uvScale[2];
   const float (*flow)[4]; // U and V from the place in the world, or NULL
   const unsigned *ranges; // triangles: (vertices - 1) << 24 | first vertex
   int count;
   unsigned char fog;
   unsigned char cutout; // the texture has holes
} sPs3WorldBatch;

// Puts the level's triangles into video memory and makes room for the picture
// with its lightmaps.
int Ps3SceneCreateWorld(const sPs3WorldVertex *vertices, int count, int atlasWidth, int atlasHeight);
void Ps3SceneFreeWorld(void);
// Writes a lightmap with a border of one texel, which repeats its outer texels:
// (width + 2) * (height + 2) texels from x, y. A texel is R, G, B and an unused
// byte, a row of the source has "row" texels.
void Ps3SceneWriteLight(int x, int y, const unsigned char *texels, int width, int height, int row);
// target = target + source * intensity / 256, at most 255, for each byte. The
// target has to be aligned to 16 bytes and is changed in whole blocks of 16.
void Ps3SceneAddLight(unsigned char *target, const unsigned char *source, int bytes, int intensity);

// The sky's picture: a cube with the faces +x, -x, +z, -z, +y, -y of the world.
// R, G, B, A bytes, "size" texels wide and high.
int Ps3SceneCreateSky(const unsigned char *const faces[6], int size);

// False if nothing can be drawn now.
int Ps3SceneBegin(const sPs3View *view);
void Ps3SceneDrawWorld(const sPs3WorldBatch *batches, int count);
// The polygons through which the sky is seen. They hide what is behind them, but
// their depth is that of the sky afterwards. With "cube" FALSE they are black.
void Ps3SceneDrawSky(const unsigned *ranges, int count, int fog, int cube);
// Water: blended, without lightmaps.
void Ps3SceneDrawWater(const sPs3WorldBatch *batch);

#ifdef __cplusplus
}
#endif

#endif // PS3_SCENE_H
