// Draws the level's polygons with the RSX (ps3_world.c). The engine still finds
// the visible cells, queues the objects and sorts what is transparent.
#ifndef PS3_WORLD_H
#define PS3_WORLD_H

#ifdef __cplusplus
extern "C" {
#endif

// Once per frame, before the cells are drawn. When the level is new, this makes
// its triangles. False: the engine has to draw the polygons itself.
int Ps3WorldReady(void);
// Draws the walls and the sky of these cells, the nearest one first.
void Ps3WorldDraw(const int *cells, int count);
// Queues the water surfaces of a cell among the transparent objects.
void Ps3WorldQueueWater(int cell);
// Draws the next water surfaces of the queue. False if none are queued here.
int Ps3WorldDrawWater(int count);

// The level is about to change or to be freed.
void Ps3WorldFree(void);
// Polygons got other textures.
void Ps3WorldTexturesChanged(void);

// Command of the remote console ("!name arguments"). False if unknown.
int Ps3WorldCommand(const char *name, const char *arguments);

#ifdef __cplusplus
}
#endif

#endif // PS3_WORLD_H
