// The RSX behind the engine's render interfaces (render_backend.h, runtime.h).
#ifndef PS3_RENDER_H
#define PS3_RENDER_H

#include <stdint.h>

// The engine draws its 2D parts (HUD, texts) on a canvas of this size, and the
// RSX doubles it. 3D is drawn with all 1920x1080 pixels. The menus have a canvas
// of 640x480.
constexpr int kPs3CanvasWidth = 960;
constexpr int kPs3CanvasHeight = 540;

// Writes the next picture to USRDIR/<name>.ppm.
void Ps3RenderScreenshot(const char *name);
bool Ps3RenderScreenshotPending();
unsigned Ps3RenderFrameNumber();
// Command of the remote console ("!name arguments"). False if unknown.
bool Ps3RenderCommand(const char *name, const char *arguments);

// ---- For drawing with other programs (ps3_scene.cpp) ------------------------------

// Sends the engine's triangles so far and sets the viewport of the 3D scene.
// The engine's state is sent again before its next triangles. The result is 0
// outside of a frame. It is the same as at the last call if nobody else has
// changed the RSX's state since; "user" says who is calling.
unsigned Ps3RenderBeginDirect(const void *user);
// The engine's screen in its pixels.
void Ps3RenderGetScreen(int *width, int *height);
// In the engine's pixels.
void Ps3RenderSetScissor(float x0, float y0, float x1, float y1);
// The depth is divided into layers: what is drawn in one of them is in front of all in
// the next ones. The one who changes the layer has to change it back to the last one.
enum ePs3DepthLayer
{
   kPs3DepthFrontNear, // as below, but before the near plane
   kPs3DepthFront,     // what the engine draws over the scene, without a depth test: the weapon
   kPs3DepthNear,      // before the near plane, see ps3_scene.h
   kPs3DepthScene      // all the rest
};
void Ps3RenderSetDepthLayer(ePs3DepthLayer layer);
// A texture of the render backend, by its handle.
void Ps3RenderBindTexture(unsigned char unit, const void *texture, bool wrap);
// For the [frames] line.
void Ps3RenderCountDraws(unsigned draws, unsigned vertices);

#endif // PS3_RENDER_H
