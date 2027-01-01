// The RSX behind the engine's render interfaces: render_backend.h (triangles,
// textures, state), runtime.h (frames, the canvas of menus and HUD) and
// event_bridge.h.
//
// The engine works on a logical screen: 640x480 in the menus, 960x540 in the
// game. 3D fills all 1920x1080 pixels, the canvas is scaled.
#include "ps3_render.h"

#include <config.h>
#include <display_window.h>
#include <event_bridge.h>
#include <render_backend.h>
#include <runtime.h>

#include <debug_text.h>
#include <ps3_base.h>
#include <ps3_profile.h>
#include <rsx_device.h>
#include <tracy/Tracy.hpp>

#include <malloc.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <vector>

extern "C" const u8 scene_vpo[];
extern "C" const u8 scene_color_fpo[];
extern "C" const u8 scene_color_fog_fpo[];
extern "C" const u8 scene_texture_fpo[];
extern "C" const u8 scene_texture_fog_fpo[];
extern "C" const u8 scene_light_fpo[];
extern "C" const u8 scene_light_fog_fpo[];

namespace
{

using namespace rsx;

// ---- Types ---------------------------------------------------------------------

struct sTexture
{
   gcmTexture gcm;
   void *memory;
   int width, height;
   int levels;
};

struct sVertex
{
   f32 position[4];
   u32 color; // R G B A
   u32 fog;   // fog in the first byte
   f32 uv0[2];
   f32 uv1[2];
};

struct sDrawState
{
   void *textures[2];
   bool wrap[2];
   bool smooth[2];
   bool depthCompare, depthWrite;
   bool alphaTest;
   bool fog;
   u8 blend;
   u32 fogColor;
};

struct sViewport
{
   int x, y, width, height;
};

constexpr u32 kBatchVertices = 3072;
constexpr int kMaxCanvasRows = 1080;

// ---- State ---------------------------------------------------------------------

bool s_ready;
bool s_open;
bool s_frameActive;
bool s_sceneActive;
bool s_cleared;    // the frame's colour and depth buffers are cleared
int s_width, s_height; // logical screen
bool s_scaleToWindow = true;
bool s_fitToViewport;
bool s_preserveCanvas;
bool s_overlayEnabled = true;
float s_gamma = 1.0f;

sVertexProgram s_vertexProgram;
const rsxProgramConst *s_screenConst, *s_fogConst;
sFragmentProgram s_programs[3][2]; // colour, texture, texture and lightmap; without and with fog

sDrawState s_state;
std::vector<sDrawState> s_stateStack;

// What the RSX was told last in this frame.
struct sBound
{
   bool valid;
   sDrawState state;
   int program;
   sViewport viewport;
   int width, height;
   u32 vertices;
} s_bound;

// Grows whenever the RSX's state changes, see Ps3RenderBeginDirect().
unsigned s_stateNumber = 1;
const void *s_directUser;
unsigned s_directNumber;

void ForgetState()
{
   s_bound.valid = false;
   ++s_stateNumber;
}

// Triangles waiting to be drawn with the same state.
sVertex *s_batch;
u32 s_batchOffset;
u32 s_batchCount;
u32 s_batchCapacity;
u8 s_batchType;
int s_batchProgram;

char s_shotName[64];

struct sStatistics
{
   u32 draws, vertices, uploads;
   u32 memory; // the most of a frame, see FrameAlloc()
   float cpu, wait, gpu, longest;
   u32 frames, late;
} s_statistics;

// ---- Canvas ----------------------------------------------------------------------

// The engine draws menus, texts and the HUD into a 8 or 16 bit picture in main
// memory. A copy of its rows shows which ones have changed. Those are converted
// into a texture; there is one for every frame in flight.
struct sCanvas
{
   const void *source;
   int width, height, depth;
   bool transparent; // pixels with the value 0 show the 3D scene
   std::vector<u8> copy;
   u32 rowGeneration[kMaxCanvasRows];
   u8 rowUsed[kMaxCanvasRows];
   u32 generation;
   u32 paletteGeneration;
   u32 palette[256];
   bool clearAllowed;
   bool direct;
} s_canvas;

struct sCanvasTexture
{
   sTexture *texture;
   u32 generation;
   u8 rowUsed[kMaxCanvasRows];
   u32 paletteGeneration;
   bool transparent;
} s_canvasTextures[3];

sTexture *s_movieTexture;

// ---- Textures ----------------------------------------------------------------------

bool PowerOfTwo(int value)
{
   return value > 0 && !(value & (value - 1));
}

int Log2(int value)
{
   int result = 0;
   while ((1 << result) < value)
      ++result;
   return result;
}

// Bits of x at even and of y at odd places, as far as both sizes have them.
void MakeSwizzle(int width, int height, u32 *tableX, u32 *tableY)
{
   const int logX = Log2(width), logY = Log2(height);
   for (int x = 0; x < width; ++x)
   {
      u32 value = 0;
      int shift = 0;
      for (int bit = 0; bit < logX; ++bit)
      {
         value |= (u32)(x >> bit & 1) << shift;
         shift += bit < logY ? 2 : 1;
      }
      tableX[x] = value;
   }
   for (int y = 0; y < height; ++y)
   {
      u32 value = 0;
      int shift = logX > 0 ? 1 : 0;
      for (int bit = 0; bit < logY; ++bit)
      {
         value |= (u32)(y >> bit & 1) << shift;
         shift += bit + 1 < logX ? 2 : 1;
      }
      tableY[y] = value;
   }
}

// Transparent texels get the colour of their neighbours: the filter mixes it
// into the edges.
void SpreadColors(u32 *pixels, int width, int height)
{
   bool any = false;
   for (int i = 0; i < width * height && !any; ++i)
      any = !(pixels[i] >> 24);
   if (!any)
      return;
   std::vector<u32> source(pixels, pixels + width * height);
   for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x)
      {
         if (source[y * width + x] >> 24)
            continue;
         u32 r = 0, g = 0, b = 0, count = 0;
         for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
            {
               const u32 near = source[((y + dy) & (height - 1)) * width + ((x + dx) & (width - 1))];
               if (near >> 24)
               {
                  r += near >> 16 & 255;
                  g += near >> 8 & 255;
                  b += near & 255;
                  ++count;
               }
            }
         pixels[y * width + x] = count ? (r / count) << 16 | (g / count) << 8 | (b / count) : 0;
      }
}

// Halves a picture. The colours are weighted with their alpha.
void Halve(const u32 *source, int width, int height, u32 *target)
{
   const int newWidth = width > 1 ? width / 2 : 1;
   const int newHeight = height > 1 ? height / 2 : 1;
   for (int y = 0; y < newHeight; ++y)
   {
      const u32 *row0 = source + (height > 1 ? y * 2 : 0) * width;
      const u32 *row1 = height > 1 ? row0 + width : row0;
      for (int x = 0; x < newWidth; ++x)
      {
         const int x0 = width > 1 ? x * 2 : 0;
         const int x1 = width > 1 ? x0 + 1 : 0;
         const u32 p[4] = {row0[x0], row0[x1], row1[x0], row1[x1]};
         if ((p[0] & p[1] & p[2] & p[3]) >> 24 == 255)
         {
            u32 rb = 0x00020002, g = 0x200;
            for (u32 value : p)
            {
               rb += value & 0x00ff00ff;
               g += value & 0x0000ff00;
            }
            *target++ = 0xff000000u | (rb >> 2 & 0x00ff00ff) | (g >> 2 & 0x0000ff00);
            continue;
         }
         u32 r = 0, g = 0, b = 0, a = 0;
         for (u32 value : p)
         {
            const u32 alpha = value >> 24;
            r += (value >> 16 & 255) * alpha;
            g += (value >> 8 & 255) * alpha;
            b += (value & 255) * alpha;
            a += alpha;
         }
         *target++ = a ? (a + 2) / 4 << 24 | r / a << 16 | g / a << 8 | b / a : p[0] & 0xffffff;
      }
   }
}

void FillTexture(sTexture *texture, std::vector<u32> &pixels)
{
   if (texture->levels == 1 && (texture->gcm.format & GCM_TEXTURE_FORMAT_LIN))
   {
      memcpy(texture->memory, pixels.data(), pixels.size() * 4);
      return;
   }
   static u32 tableX[4096], tableY[4096];
   int width = texture->width, height = texture->height;
   if (PowerOfTwo(width) && PowerOfTwo(height))
      SpreadColors(pixels.data(), width, height);
   // The texels do not follow each other: that would be slow in video memory.
   static std::vector<u32> texels, next;
   u32 count = 0;
   for (int level = 0; level < texture->levels; ++level)
      count += (width >> level ? width >> level : 1) * (height >> level ? height >> level : 1);
   texels.resize(count);
   u32 *target = texels.data();
   for (int level = 0; level < texture->levels; ++level)
   {
      MakeSwizzle(width, height, tableX, tableY);
      const u32 *source = pixels.data();
      for (int y = 0; y < height; ++y)
         for (int x = 0; x < width; ++x)
            target[tableX[x] | tableY[y]] = *source++;
      target += width * height;
      if (level + 1 < texture->levels)
      {
         next.resize((size_t)(width > 1 ? width / 2 : 1) * (height > 1 ? height / 2 : 1));
         Halve(pixels.data(), width, height, next.data());
         pixels.swap(next);
         width = width > 1 ? width / 2 : 1;
         height = height > 1 ? height / 2 : 1;
      }
   }
   memcpy(texture->memory, texels.data(), texels.size() * 4);
}

sTexture *MakeTexture(int width, int height, bool mipmaps)
{
   if (width <= 0 || height <= 0 || width > 4096 || height > 4096)
      return NULL;
   const bool swizzled = PowerOfTwo(width) && PowerOfTwo(height) && mipmaps;
   sTexture *texture = new sTexture;
   memset(texture, 0, sizeof(*texture));
   texture->width = width;
   texture->height = height;
   texture->levels = 1;
   u32 bytes = 0;
   if (swizzled)
   {
      texture->levels = Log2(width > height ? width : height) + 1;
      for (int level = 0; level < texture->levels; ++level)
         bytes += (u32)((width >> level ? width >> level : 1) * (height >> level ? height >> level : 1)) * 4;
   }
   else
      bytes = rsxAlign(64, width * 4) * height;
   texture->memory = VideoAlloc(bytes);
   if (!texture->memory)
   {
      Ps3Log("[render] no video memory for a texture of %dx%d\n", width, height);
      delete texture;
      return NULL;
   }
   gcmTexture &gcm = texture->gcm;
   gcm.format = GCM_TEXTURE_FORMAT_A8R8G8B8 | (swizzled ? GCM_TEXTURE_FORMAT_SWZ : GCM_TEXTURE_FORMAT_LIN);
   gcm.mipmap = (u8)texture->levels;
   gcm.dimension = GCM_TEXTURE_DIMS_2D;
   gcm.cubemap = GCM_FALSE;
   gcm.remap = 0xaae4;
   gcm.width = (u16)width;
   gcm.height = (u16)height;
   gcm.depth = 1;
   gcm.location = GCM_LOCATION_RSX;
   gcm.pitch = swizzled ? 0 : rsxAlign(64, width * 4);
   gcm.offset = Offset(texture->memory);
   return texture;
}

// R G B A bytes with a row length to A R G B words without gaps.
void ToWords(const void *rgba, int width, int height, int rowBytes, std::vector<u32> &pixels)
{
   pixels.resize((size_t)width * height);
   u32 *target = pixels.data();
   for (int y = 0; y < height; ++y)
   {
      const u32 *source = (const u32 *)((const u8 *)rgba + (size_t)y * rowBytes);
      for (int x = 0; x < width; ++x)
      {
         const u32 value = source[x];
         *target++ = value >> 8 | value << 24;
      }
   }
}

void ReleaseTexture(sTexture *texture)
{
   if (!texture)
      return;
   VideoFree(texture->memory);
   delete texture;
}

// ---- Drawing ----------------------------------------------------------------------

sViewport GetViewport(int width, int height, bool overlay)
{
   sViewport view = {0, 0, (int)kWidth, (int)kHeight};
   if (width <= 0 || height <= 0 || (s_sceneActive && s_fitToViewport && !overlay))
      return view;
   const float scaleX = (float)kWidth / width, scaleY = (float)kHeight / height;
   const float scale = scaleX < scaleY ? scaleX : scaleY;
   view.width = (int)(width * scale + 0.5f);
   view.height = (int)(height * scale + 0.5f);
   // The scaled size may miss the screen's by some pixels.
   if (view.width > (int)kWidth - 8)
      view.width = kWidth;
   if (view.height > (int)kHeight - 8)
      view.height = kHeight;
   view.x = ((int)kWidth - view.width) / 2;
   view.y = ((int)kHeight - view.height) / 2;
   return view;
}

void Clear(u32 mask)
{
   gcmContextData *context = Context();
   rsxSetClearColor(context, 0);
   rsxSetClearDepthStencil(context, 0xffffff00);
   rsxClearSurface(context, mask);
}

constexpr u32 kClearAll = GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A | GCM_CLEAR_Z | GCM_CLEAR_S;
constexpr u32 kClearDepth = GCM_CLEAR_Z | GCM_CLEAR_S;

void EnsureCleared()
{
   if (s_cleared)
      return;
   s_cleared = true;
   rsxSetScissor(Context(), 0, 0, kWidth, kHeight);
   Clear(kClearAll);
   ForgetState();
}

// Floors seen at a flat angle stay sharp with more than one sample.
u8 s_anisotropy = GCM_TEXTURE_MAX_ANISO_4;

void BindTexture(u8 unit, const sTexture *texture, bool wrap, bool smooth)
{
   gcmContextData *context = Context();
   rsxLoadTexture(context, unit, &texture->gcm);
   rsxTextureControl(context, unit, GCM_TRUE, 0, (u16)((texture->levels - 1) << 8),
      texture->levels > 1 ? s_anisotropy : GCM_TEXTURE_MAX_ANISO_1);
   rsxTextureFilter(context, unit, 0,
      !smooth ? GCM_TEXTURE_NEAREST : texture->levels > 1 ? GCM_TEXTURE_LINEAR_MIPMAP_LINEAR : GCM_TEXTURE_LINEAR,
      smooth ? GCM_TEXTURE_LINEAR : GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
   const u8 mode = wrap ? GCM_TEXTURE_REPEAT : GCM_TEXTURE_CLAMP_TO_EDGE;
   rsxTextureWrapMode(context, unit, mode, mode, mode, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

void SetViewport(const sViewport &view, ePs3DepthLayer layer)
{
   static const f32 depth[][2] = {{0.0f, 1.0f / 128}, {1.0f / 128, 1.0f / 64}, {1.0f / 64, 1.0f / 32},
      {1.0f / 32, 1.0f}};
   const f32 near = depth[layer][0], far = depth[layer][1];
   const f32 scale[4] = {view.width * 0.5f, view.height * -0.5f, far - near, 0.0f};
   const f32 offset[4] = {view.x + view.width * 0.5f, view.y + view.height * 0.5f, near, 0.0f};
   rsxSetViewport(Context(), (u16)view.x, (u16)view.y, (u16)view.width, (u16)view.height, near, far, scale, offset);
}

void SetViewport(const sViewport &view)
{
   SetViewport(view, kPs3DepthScene);
   rsxSetScissor(Context(), (u16)view.x, (u16)view.y, (u16)view.width, (u16)view.height);
}

void SetBlend(u8 mode)
{
   gcmContextData *context = Context();
   rsxSetBlendEnable(context, mode != kRenderBackendBlendOpaque);
   if (mode == kRenderBackendBlendAlpha)
      rsxSetBlendFunc(context, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_ONE, GCM_ONE_MINUS_SRC_ALPHA);
   else if (mode == kRenderBackendBlendMultiply)
      rsxSetBlendFunc(context, GCM_DST_COLOR, GCM_ZERO, GCM_ONE, GCM_ZERO);
   else if (mode == kRenderBackendBlendAdd)
      rsxSetBlendFunc(context, GCM_SRC_ALPHA, GCM_ONE, GCM_ONE, GCM_ONE);
}

void SetDepth(bool compare, bool write)
{
   gcmContextData *context = Context();
   // The RSX writes depth only with the test switched on.
   rsxSetDepthTestEnable(context, compare || write);
   rsxSetDepthFunc(context, compare ? GCM_LEQUAL : GCM_ALWAYS);
   rsxSetDepthWriteEnable(context, write);
}

void BindVertices(u32 offset)
{
   gcmContextData *context = Context();
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_POS, 0, offset, sizeof(sVertex), 4, GCM_VERTEX_DATA_TYPE_F32,
      GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_COLOR0, 0, offset + 16, sizeof(sVertex), 4,
      GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_COLOR1, 0, offset + 20, sizeof(sVertex), 4,
      GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX0, 0, offset + 24, sizeof(sVertex), 2,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX1, 0, offset + 32, sizeof(sVertex), 2,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_CELL);
}

// Brings the RSX to the state of the next draw. Sends only the differences.
void Apply(int program)
{
   gcmContextData *context = Context();
   const bool all = !s_bound.valid;
   const sViewport view = GetViewport(s_width, s_height, false);
   if (all)
   {
      for (u8 i = 0; i < 16; ++i)
         rsxBindVertexArrayAttrib(context, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
      Bind(s_vertexProgram);
      rsxSetCullFaceEnable(context, GCM_FALSE);
      rsxSetBlendEquation(context, GCM_FUNC_ADD, GCM_FUNC_ADD);
      rsxSetAlphaFunc(context, GCM_GEQUAL, 128);
      rsxSetShadeModel(context, GCM_SHADE_MODEL_SMOOTH);
      rsxSetColorMask(context, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
      s_bound.vertices = 0;
   }
   if (all || memcmp(&view, &s_bound.viewport, sizeof(view)))
   {
      SetViewport(view);
      s_bound.viewport = view;
   }
   if (all || s_bound.width != s_width || s_bound.height != s_height)
   {
      const f32 screen[4] = {2.0f / s_width, -2.0f / s_height, -1.0f, 1.0f};
      rsxSetVertexProgramParameter(context, s_vertexProgram.program, s_screenConst, screen);
      s_bound.width = s_width;
      s_bound.height = s_height;
   }
   if (all || s_bound.program != program)
   {
      Bind(s_programs[program >> 1][program & 1]);
      s_bound.program = program;
   }
   sDrawState &old = s_bound.state;
   const sDrawState &state = s_state;
   if (all || old.fogColor != state.fogColor)
   {
      const f32 fog[4] = {(state.fogColor >> 16 & 255) / 255.0f, (state.fogColor >> 8 & 255) / 255.0f,
         (state.fogColor & 255) / 255.0f, 1.0f};
      rsxSetVertexProgramParameter(context, s_vertexProgram.program, s_fogConst, fog);
   }
   if (all || old.blend != state.blend)
      SetBlend(state.blend);
   if (all || old.depthCompare != state.depthCompare || old.depthWrite != state.depthWrite)
      SetDepth(state.depthCompare, state.depthWrite);
   if (all || old.alphaTest != state.alphaTest)
      rsxSetAlphaTestEnable(context, state.alphaTest);
   for (int unit = 0; unit < (program >> 1); ++unit)
   {
      const sTexture *texture = (const sTexture *)state.textures[unit];
      if (all || old.textures[unit] != texture || old.wrap[unit] != state.wrap[unit] ||
          old.smooth[unit] != state.smooth[unit])
      {
         BindTexture((u8)unit, texture, state.wrap[unit], state.smooth[unit]);
         old.textures[unit] = state.textures[unit];
         old.wrap[unit] = state.wrap[unit];
         old.smooth[unit] = state.smooth[unit];
      }
   }
   void *const bound[2] = {old.textures[0], old.textures[1]};
   const bool wrap[2] = {old.wrap[0], old.wrap[1]}, smooth[2] = {old.smooth[0], old.smooth[1]};
   old = state;
   for (int unit = 0; unit < 2; ++unit)
   {
      // A texture that was not needed now is still the old one on the RSX.
      old.textures[unit] = all && unit >= (program >> 1) ? NULL : bound[unit];
      old.wrap[unit] = wrap[unit];
      old.smooth[unit] = smooth[unit];
   }
   s_bound.valid = true;
   ++s_stateNumber;
}

void FlushBatch()
{
   if (!s_batchCount)
      return;
   gcmContextData *context = Context();
   Apply(s_batchProgram);
   BindVertices(s_batchOffset);
   rsxDrawVertexArray(context, s_batchType, 0, s_batchCount);
   ++s_statistics.draws;
   s_statistics.vertices += s_batchCount;
   // The next batch goes on behind this one.
   s_batch += s_batchCount;
   s_batchOffset += s_batchCount * sizeof(sVertex);
   s_batchCapacity -= s_batchCount;
   s_batchCount = 0;
}

sVertex *AddVertices(u32 count, u8 type, int program)
{
   if (s_batchCount && (s_batchType != type || s_batchProgram != program))
      FlushBatch();
   if (s_batchCount + count > s_batchCapacity || !s_batch)
   {
      FlushBatch();
      const u32 capacity = count > kBatchVertices ? count : kBatchVertices;
      s_batch = (sVertex *)FrameAlloc(capacity * sizeof(sVertex), 128, &s_batchOffset);
      s_batchCapacity = s_batch ? capacity : 0;
      if (!s_batch)
         return NULL;
   }
   s_batchType = type;
   s_batchProgram = program;
   sVertex *result = s_batch + s_batchCount;
   s_batchCount += count;
   return result;
}

inline u32 ToByte(float value)
{
   const int byte = (int)(value * 255.0f + 0.5f);
   return byte < 0 ? 0 : byte > 255 ? 255 : (u32)byte;
}

// ---- Canvas -----------------------------------------------------------------------

u32 Expand565(u32 value)
{
   const u32 r = value >> 11 & 31, g = value >> 5 & 63, b = value & 31;
   return 0xff000000u | (r * 255 / 31) << 16 | (g * 255 / 63) << 8 | b * 255 / 31;
}

u32 Expand555(u32 value)
{
   const u32 r = value >> 10 & 31, g = value >> 5 & 31, b = value & 31;
   return 0xff000000u | (r * 255 / 31) << 16 | (g * 255 / 31) << 8 | b * 255 / 31;
}

// The rows of a canvas follow each other in memory: fetching far ahead pays, since a
// line of 128 bytes takes as long as 450 instructions to arrive.
constexpr size_t kAhead = 1024;

bool SameBytes(const u8 *a, const u8 *b, size_t length)
{
   const u64 *x = (const u64 *)a, *y = (const u64 *)b;
   size_t i = 0;
   for (; i + 128 <= length; i += 128, x += 16, y += 16)
   {
      __builtin_prefetch((const u8 *)x + kAhead);
      __builtin_prefetch((const u8 *)y + kAhead);
      u64 different = 0;
      for (int k = 0; k < 16; k += 4)
         different |= (x[k] ^ y[k]) | (x[k + 1] ^ y[k + 1]) | (x[k + 2] ^ y[k + 2]) | (x[k + 3] ^ y[k + 3]);
      if (different)
         return false;
   }
   return memcmp(a + i, b + i, length - i) == 0;
}

bool AnyByte(const u8 *a, size_t length)
{
   const u64 *x = (const u64 *)a;
   size_t i = 0;
   for (; i + 128 <= length; i += 128, x += 16)
   {
      __builtin_prefetch((const u8 *)x + kAhead);
      u64 any = 0;
      for (int k = 0; k < 16; k += 4)
         any |= x[k] | x[k + 1] | x[k + 2] | x[k + 3];
      if (any)
         return true;
   }
   for (; i < length; ++i)
      if (a[i])
         return true;
   return false;
}

size_t CanvasRowBytes(int width, int depth)
{
   return ((size_t)width * (depth == 8 ? 1 : 2) + 15) & ~(size_t)15;
}

bool CaptureCanvas(const void *pixels, int width, int height, int rowBytes, int depth, const u8 *palette, int x0,
   int y0, int x1, int y1)
{
   if (!pixels || width <= 0 || height <= 0 || height > kMaxCanvasRows ||
       (depth != 8 && depth != 15 && depth != 16) || (depth == 8 && !palette))
      return false;
   sCanvas &canvas = s_canvas;
   const size_t stride = CanvasRowBytes(width, depth);
   const size_t bytes = (size_t)width * (depth == 8 ? 1 : 2);
   ++canvas.generation;
   if (canvas.source != pixels || canvas.width != width || canvas.height != height || canvas.depth != depth)
   {
      canvas.copy.assign(stride * height, 0);
      for (int y = 0; y < height; ++y)
         canvas.rowGeneration[y] = canvas.generation;
      memset(canvas.rowUsed, 0, sizeof(canvas.rowUsed));
      x0 = y0 = 0;
      x1 = width;
      y1 = height;
   }
   y0 = y0 < 0 ? 0 : y0;
   y1 = y1 > height ? height : y1;
   canvas.source = pixels;
   canvas.width = width;
   canvas.height = height;
   canvas.depth = depth;
   canvas.transparent = s_sceneActive;
   canvas.clearAllowed = x0 <= 0 && y0 <= 0 && x1 >= width && y1 >= height;
   for (int y = y0; y < y1; ++y)
   {
      const u8 *source = (const u8 *)pixels + (size_t)y * rowBytes;
      u8 *copy = canvas.copy.data() + y * stride;
      // Most rows of the HUD are empty, and were so before.
      if (canvas.rowUsed[y] ? SameBytes(source, copy, bytes) : !AnyByte(source, bytes))
         continue;
      memcpy(copy, source, bytes);
      canvas.rowGeneration[y] = canvas.generation;
      canvas.rowUsed[y] = AnyByte(copy, bytes);
   }
   if (depth == 8)
   {
      bool changed = !canvas.paletteGeneration;
      for (int i = 0; i < 256; ++i)
      {
         const u32 color = 0xff000000u | (u32)palette[i * 3] << 16 | (u32)palette[i * 3 + 1] << 8 | palette[i * 3 + 2];
         changed |= canvas.palette[i] != color;
         canvas.palette[i] = color;
      }
      if (changed)
         ++canvas.paletteGeneration;
   }
   return true;
}

void ConvertRow(const u8 *source, u32 *target, int width, int depth, bool transparent, const u32 *palette)
{
   if (depth == 8)
   {
      for (int x = 0; x < width; ++x)
         target[x] = transparent && !source[x] ? 0 : palette[source[x]];
      return;
   }
   const u16 *pixels = (const u16 *)source;
   u32 last = 0x10000, color = 0;
   for (int x = 0; x < width; ++x)
   {
      const u32 value = pixels[x];
      if (value != last)
      {
         last = value;
         color = !value && transparent ? 0 : depth == 16 ? Expand565(value) : Expand555(value);
      }
      target[x] = color;
   }
}

// Brings this frame's canvas texture up to date.
sTexture *UpdateCanvasTexture()
{
   sCanvas &canvas = s_canvas;
   if (!canvas.source)
      return NULL;
   sCanvasTexture &slot = s_canvasTextures[FrameNumber() % 3];
   bool all = slot.transparent != canvas.transparent ||
      (canvas.depth == 8 && slot.paletteGeneration != canvas.paletteGeneration);
   if (!slot.texture || slot.texture->width != canvas.width || slot.texture->height != canvas.height)
   {
      ReleaseTexture(slot.texture);
      slot.texture = MakeTexture(canvas.width, canvas.height, false);
      all = true;
      if (!slot.texture)
         return NULL;
   }
   const size_t stride = CanvasRowBytes(canvas.width, canvas.depth);
   u32 line[2048] __attribute__((aligned(128)));
   for (int y = 0; y < canvas.height; ++y)
   {
      if (!all && canvas.rowGeneration[y] <= slot.generation)
         continue;
      u8 *target = (u8 *)slot.texture->memory + (size_t)y * slot.texture->gcm.pitch;
      if (canvas.transparent && !canvas.rowUsed[y])
      {
         if (all || slot.rowUsed[y])
            memset(target, 0, (size_t)canvas.width * 4);
      }
      else
      {
         ConvertRow(canvas.copy.data() + y * stride, line, canvas.width, canvas.depth, canvas.transparent,
            canvas.palette);
         memcpy(target, line, (size_t)canvas.width * 4);
      }
      slot.rowUsed[y] = canvas.rowUsed[y];
   }
   slot.generation = canvas.generation;
   slot.paletteGeneration = canvas.paletteGeneration;
   slot.transparent = canvas.transparent;
   return slot.texture;
}

// Draws a picture over the screen. With "blend" its colours are premultiplied.
void DrawPicture(const sTexture *texture, const sViewport &view, float v0, float v1, bool blend)
{
   gcmContextData *context = Context();
   u32 offset;
   sVertex *v = (sVertex *)FrameAlloc(4 * sizeof(sVertex), 128, &offset);
   if (!v)
      return;
   memset(v, 0, 4 * sizeof(sVertex));
   for (int i = 0; i < 4; ++i)
   {
      const bool right = i == 1 || i == 2, down = i >= 2;
      const float vertical = down ? v1 : v0;
      v[i].position[0] = right ? 1.0f : 0.0f;
      v[i].position[1] = vertical;
      v[i].position[3] = 1.0f;
      v[i].color = 0xffffffff;
      v[i].uv0[0] = right ? 1.0f : 0.0f;
      v[i].uv0[1] = vertical;
   }
   ForgetState();
   for (u8 i = 0; i < 16; ++i)
      rsxBindVertexArrayAttrib(context, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   SetViewport(view);
   Bind(s_vertexProgram);
   Bind(s_programs[1][0]);
   const f32 screen[4] = {2.0f, -2.0f, -1.0f, 1.0f};
   rsxSetVertexProgramParameter(context, s_vertexProgram.program, s_screenConst, screen);
   rsxSetCullFaceEnable(context, GCM_FALSE);
   rsxSetAlphaTestEnable(context, GCM_FALSE);
   SetDepth(false, false);
   rsxSetBlendEnable(context, blend);
   rsxSetBlendEquation(context, GCM_FUNC_ADD, GCM_FUNC_ADD);
   rsxSetBlendFunc(context, GCM_ONE, GCM_ONE_MINUS_SRC_ALPHA, GCM_ONE, GCM_ONE_MINUS_SRC_ALPHA);
   BindTexture(0, texture, false, true);
   BindVertices(offset);
   rsxDrawVertexArray(context, GCM_TYPE_QUADS, 0, 4);
}

void DrawCanvas()
{
   if (!s_overlayEnabled)
      return;
   const sTexture *texture = UpdateCanvasTexture();
   if (!texture)
      return;
   const sViewport view = GetViewport(s_canvas.width, s_canvas.height, true);
   if (!s_canvas.transparent)
   {
      DrawPicture(texture, view, 0.0f, 1.0f, s_sceneActive);
      return;
   }
   // Only the rows with pixels, in blocks.
   const int height = s_canvas.height;
   for (int y = 0; y < height;)
   {
      if (!s_canvas.rowUsed[y])
      {
         ++y;
         continue;
      }
      int end = y + 1, gap = 0;
      while (end + gap < height && gap < 16)
         if (s_canvas.rowUsed[end + gap])
         {
            end += gap + 1;
            gap = 0;
         }
         else
            ++gap;
      // One row more on both sides for the filter.
      const float v0 = (float)(y > 0 ? y - 1 : 0) / height;
      const float v1 = (float)(end < height ? end + 1 : height) / height;
      DrawPicture(texture, view, v0, v1, true);
      y = end;
   }
}

// ---- Frames ------------------------------------------------------------------------

bool InitRenderer()
{
   if (s_ready)
      return true;
   if (!rsx::Init())
   {
      Ps3Log("[render] the RSX did not start\n");
      return false;
   }
   DebugTextInit();
   s_vertexProgram = LoadVertexProgram(scene_vpo);
   s_screenConst = rsxVertexProgramGetConst(s_vertexProgram.program, "screen");
   s_fogConst = rsxVertexProgramGetConst(s_vertexProgram.program, "fogColor");
   s_programs[0][0] = LoadFragmentProgram(scene_color_fpo);
   s_programs[0][1] = LoadFragmentProgram(scene_color_fog_fpo);
   s_programs[1][0] = LoadFragmentProgram(scene_texture_fpo);
   s_programs[1][1] = LoadFragmentProgram(scene_texture_fog_fpo);
   s_programs[2][0] = LoadFragmentProgram(scene_light_fpo);
   s_programs[2][1] = LoadFragmentProgram(scene_light_fog_fpo);
   s_state.wrap[0] = true;
   s_state.smooth[0] = s_state.smooth[1] = true;
   s_ready = true;
   return true;
}

void SaveScreenshot()
{
   u32 *pixels = (u32 *)memalign(128, kWidth * kHeight * 4);
   if (pixels && ReadScreen(pixels))
   {
      char name[128];
      snprintf(name, sizeof(name), PS3_USR_DIR "/%s.ppm", s_shotName);
      FILE *file = fopen(name, "wb");
      if (file)
      {
         fprintf(file, "P6\n%u %u\n255\n", kWidth, kHeight);
         u8 *out = (u8 *)pixels;
         for (u32 i = 0; i < kWidth * kHeight; ++i)
         {
            const u32 color = pixels[i];
            *out++ = (u8)(color >> 16);
            *out++ = (u8)(color >> 8);
            *out++ = (u8)color;
         }
         fwrite(pixels, 3, kWidth * kHeight, file);
         fclose(file);
         Ps3Log("[shot] %s\n", name);
      }
   }
   free(pixels);
   s_shotName[0] = 0;
}

// Writes the engine's 2D picture as it was captured, for tests.
void DumpCanvas(const char *file)
{
   const sCanvas &canvas = s_canvas;
   int used = 0;
   for (int y = 0; y < canvas.height; ++y)
      used += canvas.rowUsed[y] != 0;
   Ps3Log("[canvas] %dx%d, %d bits, generation %u, %d rows used, transparent %d, overlay %d\n", canvas.width,
      canvas.height, canvas.depth, (unsigned)canvas.generation, used, canvas.transparent, s_overlayEnabled);
   if (!canvas.source)
      return;
   char name[256];
   snprintf(name, sizeof(name), PS3_USR_DIR "/%s.ppm", file);
   FILE *output = fopen(name, "wb");
   if (!output)
      return;
   fprintf(output, "P6\n%d %d\n255\n", canvas.width, canvas.height);
   std::vector<u32> line(canvas.width);
   std::vector<u8> bytes(canvas.width * 3);
   for (int y = 0; y < canvas.height; ++y)
   {
      ConvertRow(canvas.copy.data() + y * CanvasRowBytes(canvas.width, canvas.depth), line.data(), canvas.width,
         canvas.depth, false, canvas.palette);
      for (int x = 0; x < canvas.width; ++x)
      {
         bytes[x * 3] = (u8)(line[x] >> 16);
         bytes[x * 3 + 1] = (u8)(line[x] >> 8);
         bytes[x * 3 + 2] = (u8)line[x];
      }
      fwrite(bytes.data(), 1, bytes.size(), output);
   }
   fclose(output);
   Ps3Log("[canvas] %s\n", name);
}

// Logs what the frames since the last time were like.
u64 s_statisticsStart;

void PrintStatistics()
{
   const u64 now = Ps3Ticks();
   sStatistics &stats = s_statistics;
   if (s_statisticsStart && stats.frames)
   {
      const float seconds = Ps3TicksToMs(now - s_statisticsStart) * 0.001f;
      const float n = 1.0f / stats.frames;
      const struct mallinfo heap = mallinfo();
      Ps3Log("[frames] %.1f fps, cpu %.1f ms (longest %.1f), gpu %.1f ms, wait %.1f ms, late %u, draws %u, "
             "vertices %u, textures %u, frame memory %u KB, video free %u MB, memory free %u MB, heap %.1f MB, "
             "%.1f of it free in %u pieces\n",
         stats.frames / seconds, stats.cpu * n, stats.longest, stats.gpu * n, stats.wait * n, stats.late,
         stats.draws / stats.frames, stats.vertices / stats.frames, stats.uploads, stats.memory >> 10,
         VideoFreeBytes() >> 20, Ps3FreeMemory() >> 20, heap.arena / 1048576.0f, heap.fordblks / 1048576.0f,
         (unsigned)heap.ordblks);
   }
   s_statisticsStart = now;
   memset(&stats, 0, sizeof(stats));
}

void CountFrame()
{
   const sFrameTimes &times = LastTimes();
   sStatistics &stats = s_statistics;
   stats.cpu += times.cpuMs;
   if (stats.longest < times.cpuMs)
      stats.longest = times.cpuMs;
   stats.wait += times.waitMs;
   stats.gpu += times.gpuMs;
   ++stats.frames;
   stats.late += times.vblanks > 1;
   if (stats.memory < FrameAllocUsed())
      stats.memory = FrameAllocUsed();
   if (Ps3Ticks() - s_statisticsStart >= (u64)PS3_TIMEBASE_HZ * 5)
      PrintStatistics();
}

void BeginRsxFrame()
{
   ZoneScopedN("Wait for the screen");
   rsx::BeginFrame();
   rsxInvalidateVertexCache(Context());
   rsxInvalidateTextureCache(Context(), GCM_INVALIDATE_TEXTURE);
   s_cleared = false;
   ForgetState();
   s_batch = NULL;
   s_batchCount = s_batchCapacity = 0;
}

void EndRsxFrame()
{
   rsx::EndFrame();
   Ps3WatchAlive();
   CountFrame();
   if (s_shotName[0])
      SaveScreenshot();
}

void BeginApplicationFrame()
{
   if (!s_frameActive)
   {
      s_canvas.clearAllowed = s_canvas.clearAllowed && s_canvas.direct;
      s_canvas.direct = false;
   }
   if (!s_open || s_frameActive)
      return;
   BeginRsxFrame();
   s_frameActive = true;
}

void EndApplicationFrame()
{
   if (!s_frameActive)
      return;
   FlushBatch();
   EnsureCleared();
   {
      ZoneScopedN("Canvas");
      DrawCanvas();
   }
   s_sceneActive = false;
   EndRsxFrame();
   s_frameActive = false;
}

} // namespace

// ---- ps3_render.h ---------------------------------------------------------------------

void Ps3RenderScreenshot(const char *name)
{
   snprintf(s_shotName, sizeof(s_shotName), "%s", name);
}

bool Ps3RenderScreenshotPending()
{
   return s_shotName[0] != 0;
}

unsigned Ps3RenderFrameNumber()
{
   return rsx::FrameNumber();
}

bool Ps3RenderCommand(const char *command, const char *arguments)
{
   if (!strcmp(command, "canvas"))
   {
      DumpCanvas(*arguments ? arguments : "canvas");
      return true;
   }
   if (!strcmp(command, "stats"))
   {
      PrintStatistics();
      return true;
   }
   if (!strcmp(command, "gpu"))
   {
      rsx::HoldFrames(atoi(arguments) != 0);
      return true;
   }
   if (!strcmp(command, "aniso"))
   {
      const int samples = atoi(arguments);
      s_anisotropy = samples >= 4 ? GCM_TEXTURE_MAX_ANISO_4 : samples == 2 ? GCM_TEXTURE_MAX_ANISO_2 : GCM_TEXTURE_MAX_ANISO_1;
      return true;
   }
   return false;
}

unsigned Ps3RenderBeginDirect(const void *user)
{
   if (!s_frameActive || s_width <= 0)
      return 0;
   FlushBatch();
   EnsureCleared();
   if (s_directUser != user || s_directNumber != s_stateNumber)
   {
      SetViewport(GetViewport(s_width, s_height, false));
      ForgetState();
      s_directUser = user;
      s_directNumber = s_stateNumber;
   }
   return s_directNumber;
}

void Ps3RenderGetScreen(int *width, int *height)
{
   *width = s_width;
   *height = s_height;
}

void Ps3RenderSetScissor(float x0, float y0, float x1, float y1)
{
   const sViewport view = GetViewport(s_width, s_height, false);
   const float scaleX = (float)view.width / s_width, scaleY = (float)view.height / s_height;
   x0 = x0 < 0.0f ? 0.0f : x0;
   y0 = y0 < 0.0f ? 0.0f : y0;
   x1 = x1 > s_width ? (float)s_width : x1 < x0 ? x0 : x1;
   y1 = y1 > s_height ? (float)s_height : y1 < y0 ? y0 : y1;
   const int left = view.x + (int)(x0 * scaleX + 0.5f), top = view.y + (int)(y0 * scaleY + 0.5f);
   const int right = view.x + (int)(x1 * scaleX + 0.5f), bottom = view.y + (int)(y1 * scaleY + 0.5f);
   rsxSetScissor(Context(), (u16)left, (u16)top, (u16)(right - left), (u16)(bottom - top));
}

void Ps3RenderSetDepthLayer(ePs3DepthLayer layer)
{
   SetViewport(GetViewport(s_width, s_height, false), layer);
}

void Ps3RenderBindTexture(unsigned char unit, const void *texture, bool wrap)
{
   BindTexture(unit, (const sTexture *)texture, wrap, true);
}

void Ps3RenderCountDraws(unsigned draws, unsigned vertices)
{
   s_statistics.draws += draws;
   s_statistics.vertices += vertices;
}

// ---- runtime.h ------------------------------------------------------------------------

bool DarkRenderOpen(int width, int height, const char *title)
{
   if (!InitRenderer() || !SDLDisplayOpenWindow(width, height, title))
      return false;
   if (s_width != width || s_height != height)
      Ps3Log("[render] logical screen %dx%d\n", width, height);
   s_width = width;
   s_height = height;
   s_open = true;
   return true;
}

void DarkRenderClose(void)
{
   if (!s_ready)
      return;
   if (s_frameActive)
      EndApplicationFrame();
   SDLDisplayCloseWindow();
   s_open = false;
   s_ready = false;
   rsx::Shutdown();
}

void DarkRenderPresentRect(const void *pixels, int width, int height, int rowBytes, int bitDepth,
   const uint8_t *palette, int x0, int y0, int x1, int y1)
{
   s_canvas.direct = false;
   CaptureCanvas(pixels, width, height, rowBytes, bitDepth, palette, x0, y0, x1, y1);
}

void DarkRenderPresent(const void *pixels, int width, int height, int rowBytes, int bitDepth, const uint8_t *palette)
{
   DarkRenderPresentRect(pixels, width, height, rowBytes, bitDepth, palette, 0, 0, width, height);
}

bool DarkRenderTakeResize(int *, int *)
{
   return false;
}

void DarkRenderBeginApplicationFrame(void)
{
   BeginApplicationFrame();
}

void DarkRenderEndApplicationFrame(void)
{
   EndApplicationFrame();
}

void DarkRenderPresentProgress(void)
{
   if (!s_open)
      return;
   const bool resume = s_frameActive;
   if (!resume)
      BeginApplicationFrame();
   EndApplicationFrame();
   if (resume)
      BeginApplicationFrame();
}

bool DarkRenderHasDirectCanvas()
{
   return s_canvas.direct;
}

void DarkRenderInvalidateCanvas()
{
   s_canvas.source = NULL;
   s_canvas.width = s_canvas.height = 0;
   s_canvas.clearAllowed = s_canvas.direct = false;
}

bool DarkRenderPresentMovieFrame(const void *rgba, int width, int height, int rowBytes)
{
   if (!s_open || !rgba || width <= 0 || height <= 0)
      return false;
   const bool resume = s_frameActive;
   if (resume)
      EndApplicationFrame();
   BeginRsxFrame();
   // Each movie frame gets new memory: the last ones are still being drawn.
   ReleaseTexture(s_movieTexture);
   s_movieTexture = MakeTexture(width, height, false);
   if (s_movieTexture)
   {
      std::vector<u32> pixels;
      ToWords(rgba, width, height, rowBytes, pixels);
      for (int y = 0; y < height; ++y)
         memcpy((u8 *)s_movieTexture->memory + (size_t)y * s_movieTexture->gcm.pitch, &pixels[(size_t)y * width],
            (size_t)width * 4);
      EnsureCleared();
      DrawPicture(s_movieTexture, GetViewport(width, height, true), 0.0f, 1.0f, false);
   }
   EndRsxFrame();
   if (resume)
      BeginApplicationFrame();
   return s_movieTexture != NULL;
}

// ---- event_bridge.h ---------------------------------------------------------------------

bool DarkRenderBeginEventPump(void)
{
   return s_open;
}

void DarkRenderEndEventPump(void)
{
}

void DarkRenderWindowResized(void)
{
}

void DarkRenderWindowMinimized(void)
{
}

void DarkRenderWindowRestored(void)
{
}

void DarkRenderApplicationSuspended(void)
{
}

void DarkRenderApplicationResumed(void)
{
}

// ---- render_backend.h ---------------------------------------------------------------------

extern "C" int RenderBackendVulkanEnumeratePhysicalDevices(void)
{
   return 1;
}

extern "C" const char *RenderBackendVulkanPhysicalDeviceName(int)
{
   return "RSX";
}

extern "C" {

int RenderBackendAvailable(void)
{
   return s_ready;
}

int RenderBackendPresentCanvasRect(const void *pixels, int width, int height, int rowBytes, int depth,
   const uint8_t *palette, int x0, int y0, int x1, int y1)
{
   if (!s_frameActive || !s_sceneActive || s_preserveCanvas)
      return 0;
   if (!CaptureCanvas(pixels, width, height, rowBytes, depth, palette, x0, y0, x1, y1))
      return 0;
   s_canvas.direct = true;
   return 1;
}

int RenderBackendClearOverlayPixels(void *pixels, int width, int height, int rowBytes, int depth)
{
   sCanvas &canvas = s_canvas;
   const bool allowed = canvas.clearAllowed;
   canvas.clearAllowed = false;
   if (!allowed || pixels != canvas.source || width != canvas.width || height != canvas.height ||
       depth != canvas.depth)
      return 0;
   const size_t bytes = (size_t)width * (depth == 8 ? 1 : 2);
   for (int y = 0; y < height; ++y)
      if (canvas.rowUsed[y])
         memset((u8 *)pixels + (size_t)y * rowBytes, 0, bytes);
   return 1;
}

void RenderBackendSetGamma(float gamma)
{
   if (gamma > 0.0f)
      s_gamma = gamma;
}

void RenderBackendSetPhysicalDeviceIndex(int)
{
}

void RenderBackendSetScaleToWindow(int enabled)
{
   s_scaleToWindow = enabled != 0;
}

void RenderBackendSetFitToViewport(int enabled)
{
   FlushBatch();
   s_fitToViewport = enabled != 0;
}

void RenderBackendSetPreserveCanvas(int enabled)
{
   s_preserveCanvas = enabled != 0;
}

int RenderBackendPreserveCanvas(void)
{
   return s_preserveCanvas;
}

void RenderBackendSetCanvasOverlayEnabled(int enabled)
{
   s_overlayEnabled = enabled != 0;
}

int RenderBackendCanvasOverlayEnabled(void)
{
   return s_overlayEnabled;
}

void RenderBackendSetWindowedClientSizeHint(int, int)
{
}

int RenderBackendGetClientSize(int *width, int *height)
{
   if (!width || !height || !s_ready)
      return 0;
   *width = kPs3CanvasWidth;
   *height = kPs3CanvasHeight;
   return 1;
}

float RenderBackendGetPixelScale(void)
{
   return s_width > 0 ? (float)GetViewport(s_width, s_height, false).width / s_width : 1.0f;
}

int RenderBackendGetSettledClientSize(int *width, int *height)
{
   return RenderBackendGetClientSize(width, height);
}

int RenderBackendGetLogicalSize(int *width, int *height)
{
   if (!width || !height || s_width <= 0 || s_height <= 0)
      return 0;
   *width = s_width;
   *height = s_height;
   return 1;
}

// A point of the client is a canvas point of the game: 2x2 pixels.
constexpr int kClientPoint = kWidth / kPs3CanvasWidth;

int RenderBackendClientToLogicalPoint(int *x, int *y)
{
   const sViewport view = GetViewport(s_width, s_height, true);
   *x = (*x * kClientPoint - view.x) * s_width / view.width;
   *y = (*y * kClientPoint - view.y) * s_height / view.height;
   return 1;
}

int RenderBackendLogicalToClientPoint(int *x, int *y)
{
   const sViewport view = GetViewport(s_width, s_height, true);
   *x = (view.x + *x * view.width / s_width) / kClientPoint;
   *y = (view.y + *y * view.height / s_height) / kClientPoint;
   return 1;
}

void RenderBackendPresentProgress(void)
{
   DarkRenderPresentProgress();
}

int RenderBackendBeginScene(void)
{
   if (!s_frameActive)
      return 0;
   FlushBatch();
   if (!s_preserveCanvas)
   {
      if (s_cleared)
      {
         rsxSetScissor(Context(), 0, 0, kWidth, kHeight);
         Clear(kClearAll);
         ForgetState();
      }
      else
         EnsureCleared();
   }
   s_sceneActive = true;
   return 1;
}

void RenderBackendDeactivateScene(void)
{
   s_sceneActive = false;
}

void RenderBackendClearDepth(void)
{
   if (!s_frameActive)
      return;
   FlushBatch();
   EnsureCleared();
   rsxSetScissor(Context(), 0, 0, kWidth, kHeight);
   Clear(kClearDepth);
   ForgetState();
}

static void ClearRect(int x0, int y0, int x1, int y1, u32 mask)
{
   if (!s_frameActive || s_width <= 0 || s_height <= 0)
      return;
   x0 = x0 < 0 ? 0 : x0;
   y0 = y0 < 0 ? 0 : y0;
   x1 = x1 > s_width ? s_width : x1;
   y1 = y1 > s_height ? s_height : y1;
   if (x1 <= x0 || y1 <= y0)
      return;
   FlushBatch();
   EnsureCleared();
   const sViewport view = GetViewport(s_width, s_height, false);
   const int left = view.x + x0 * view.width / s_width, right = view.x + x1 * view.width / s_width;
   const int top = view.y + y0 * view.height / s_height, bottom = view.y + y1 * view.height / s_height;
   rsxSetScissor(Context(), (u16)left, (u16)top, (u16)(right - left), (u16)(bottom - top));
   Clear(mask);
   ForgetState();
}

void RenderBackendClearDepthRect(int x0, int y0, int x1, int y1)
{
   ClearRect(x0, y0, x1, y1, kClearDepth);
}

void RenderBackendClearCanvasRegion(int x, int y, int width, int height)
{
   ClearRect(x, y, x + width, y + height, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A);
}

void RenderBackendPushDrawState(void)
{
   s_stateStack.push_back(s_state);
}

void RenderBackendPopDrawState(void)
{
   if (s_stateStack.empty())
      return;
   FlushBatch();
   s_state = s_stateStack.back();
   s_stateStack.pop_back();
}

void RenderBackendSetDepth(int compare, int write)
{
   if (s_state.depthCompare == (compare != 0) && s_state.depthWrite == (write != 0))
      return;
   FlushBatch();
   s_state.depthCompare = compare != 0;
   s_state.depthWrite = write != 0;
}

void RenderBackendSetBlend(int mode)
{
   if (s_state.blend == mode)
      return;
   FlushBatch();
   s_state.blend = (u8)mode;
}

void RenderBackendSetAlphaTest(int enabled)
{
   if (s_state.alphaTest == (enabled != 0))
      return;
   FlushBatch();
   s_state.alphaTest = enabled != 0;
}

void RenderBackendSetSampler(int level, int wrap, int smooth)
{
   if (level < 0 || level > 1 || (s_state.wrap[level] == (wrap != 0) && s_state.smooth[level] == (smooth != 0)))
      return;
   FlushBatch();
   s_state.wrap[level] = wrap != 0;
   s_state.smooth[level] = smooth != 0;
}

void RenderBackendSetFog(int enabled, uint32_t rgb)
{
   if (s_state.fog == (enabled != 0) && s_state.fogColor == rgb)
      return;
   FlushBatch();
   s_state.fog = enabled != 0;
   s_state.fogColor = rgb;
}

void *RenderBackendCreateTexture(int width, int height, const void *rgba, int rowBytes)
{
   if (!s_ready || !rgba)
      return NULL;
   sTexture *texture = MakeTexture(width, height, PowerOfTwo(width) && PowerOfTwo(height));
   if (!texture)
      return NULL;
   PS3_ZONE("Texture upload");
   static std::vector<u32> pixels;
   ToWords(rgba, width, height, rowBytes, pixels);
   FillTexture(texture, pixels);
   ++s_statistics.uploads;
   PS3_ZONE_END();
   return texture;
}

int RenderBackendUpdateTexture(void *texture, int width, int height, const void *rgba, int rowBytes)
{
   sTexture *target = (sTexture *)texture;
   if (!target || target->width != width || target->height != height || !rgba)
      return 0;
   FlushBatch();
   // The old contents are still being drawn: the new ones get memory of their own.
   sTexture *fresh = (sTexture *)RenderBackendCreateTexture(width, height, rgba, rowBytes);
   if (!fresh)
      return 0;
   const sTexture old = *target;
   *target = *fresh;
   VideoFree(old.memory);
   delete fresh;
   ForgetState();
   return 1;
}

void RenderBackendDestroyTexture(void *texture)
{
   if (!texture)
      return;
   FlushBatch();
   for (void *&bound : s_state.textures)
      if (bound == texture)
         bound = NULL;
   for (void *&bound : s_bound.state.textures)
      if (bound == texture)
         bound = NULL;
   if (s_ready)
      ReleaseTexture((sTexture *)texture);
}

void RenderBackendBindTexture(int level, void *texture)
{
   if (level < 0 || level > 1 || s_state.textures[level] == texture)
      return;
   FlushBatch();
   s_state.textures[level] = texture;
}

int RenderBackendDraw(int primitive, const sRenderBackendVertex *vertices, int count, int useSecondTexture)
{
   if (!s_frameActive || count <= 0 || s_width <= 0)
      return 0;
   EnsureCleared();
   const int stage = !s_state.textures[0] ? 0 : useSecondTexture && s_state.textures[1] ? 2 : 1;
   sVertex *target = AddVertices((u32)count,
      primitive == kRenderBackendTriangles ? GCM_TYPE_TRIANGLES :
      primitive == kRenderBackendLines ? GCM_TYPE_LINES : GCM_TYPE_POINTS, stage << 1 | (s_state.fog ? 1 : 0));
   if (!target)
      return 0;
   for (int i = 0; i < count; ++i, ++target, ++vertices)
   {
      target->position[0] = vertices->x;
      target->position[1] = vertices->y;
      target->position[2] = vertices->z;
      target->position[3] = vertices->rhw > 1e-6f ? vertices->rhw : 1e-6f;
      target->color = ToByte(vertices->r) << 24 | ToByte(vertices->g) << 16 | ToByte(vertices->b) << 8 |
         ToByte(vertices->a);
      target->fog = ToByte(vertices->fog) << 24;
      target->uv0[0] = vertices->u0;
      target->uv0[1] = vertices->v0;
      target->uv1[0] = vertices->u1;
      target->uv1[1] = vertices->v1;
   }
   return 1;
}

void RenderBackendTraceReset(void)
{
}

void RenderBackendTrace(const char *, ...)
{
}

} // extern "C"
