// Text drawn directly to the screen, for tests, measurements and error screens.
#ifndef DEBUG_TEXT_H
#define DEBUG_TEXT_H

#include "rsx_device.h"

namespace rsx
{

bool DebugTextInit();
// Position in pixels, size in pixels per font pixel (the font is 8x16).
void DebugText(float x, float y, float size, u32 rgba, const char *format, ...)
   __attribute__((format(printf, 5, 6)));
// Draws all text of the frame. Changes programs, textures and render state.
void DebugTextFlush();

} // namespace rsx

#endif // DEBUG_TEXT_H
