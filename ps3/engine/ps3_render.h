// The RSX behind the engine's render interfaces (render_backend.h, runtime.h).
#ifndef PS3_RENDER_H
#define PS3_RENDER_H

#include <stdint.h>

// Writes the next picture to USRDIR/<name>.ppm.
void Ps3RenderScreenshot(const char *name);
// Command of the remote console ("!name arguments"). False if unknown.
bool Ps3RenderCommand(const char *name, const char *arguments);

#endif // PS3_RENDER_H
