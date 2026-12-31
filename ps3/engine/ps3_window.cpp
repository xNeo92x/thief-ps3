// The engine's "window" is the whole TV picture, see display_window.h.
#include "ps3_render.h"

#include <display_window.h>
#include <render_backend.h>

namespace
{
bool s_open;
bool s_relativeMouse;
}

bool SDLDisplayOpenWindow(int, int, const char *)
{
   s_open = true;
   return true;
}

void SDLDisplayCloseWindow(void)
{
   s_open = false;
}

SDL_Window *SDLDisplayGetWindow(void)
{
   // Callers only ask whether there is a window.
   return s_open ? (SDL_Window *)&s_open : nullptr;
}

void SDLDisplayGetWindowMetrics(int *clientWidth, int *clientHeight, int *drawableWidth, int *drawableHeight)
{
   if (clientWidth && clientHeight)
   {
      *clientWidth = kPs3CanvasWidth;
      *clientHeight = kPs3CanvasHeight;
   }
   if (drawableWidth && drawableHeight)
   {
      *drawableWidth = 1920;
      *drawableHeight = 1080;
   }
}

bool SDLDisplayWindowIsMinimized(void)
{
   return false;
}

bool SDLDisplayStartupWindowPending(void)
{
   return false;
}

bool SDLDisplayShowForPresentation(void)
{
   return true;
}

void SDLDisplayRevealAfterPresent(void)
{
}

bool SDLDisplaySetFullscreen(bool)
{
   return true;
}

void SDLDisplaySetTitle(const char *)
{
}

void SDLDisplaySetNativeCursorVisible(bool)
{
}

void SDLDisplaySetMousePositionLogical(int, int)
{
}

void SDLDisplaySetRelativeMouse(bool enabled)
{
   s_relativeMouse = enabled;
}

void SDLDisplaySetFocused(bool)
{
}

bool SDLDisplayRelativeMouseActive(void)
{
   return s_relativeMouse;
}

void SDLDisplaySetWindowedClientSizeHint(int, int)
{
}
