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
// Command of the remote console ("!name arguments"). False if unknown.
bool Ps3RenderCommand(const char *name, const char *arguments);

#endif // PS3_RENDER_H
