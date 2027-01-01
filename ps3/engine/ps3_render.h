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
// The engine's state is sent again before its next triangles. False outside of
// a frame.
bool Ps3RenderBeginDirect();
// A texture of the render backend, by its handle.
void Ps3RenderBindTexture(unsigned char unit, const void *texture, bool wrap);
// For the [frames] line.
void Ps3RenderCountDraws(unsigned draws, unsigned vertices);

#endif // PS3_RENDER_H
