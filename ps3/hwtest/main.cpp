// Hardware test: 1080p60 output, pad, console, and the numbers the design of
// the renderer rests on (fill rate, draw calls, vertices, memory speed).
#include "../base/ps3_base.h"
#include "../base/ps3_thread.h"
#include "../gfx/debug_text.h"
#include "../gfx/rsx_device.h"
#include "sound_test.h"

#include <altivec.h>
#include <io/pad.h>
#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/process.h>
#include <sys/systime.h>

SYS_PROCESS_PARAM(1001, 0x100000);

extern "C" const u8 basic_vpo[];
extern "C" const u8 basic_color_fpo[];
extern "C" const u8 basic_texture_fpo[];
extern "C" const u8 test_lightmap_fpo[];

using namespace rsx;

namespace
{

struct sVertex
{
   f32 position[4];
   u32 color;
   f32 uv[2];
};

sVertexProgram s_vertexProgram;
sFragmentProgram s_color, s_textured, s_lightmapped;
gcmTexture s_image; // 256x256 with mipmaps, swizzled, 32 bits
gcmTexture s_light; // 256x256 without mipmaps, linear, 8 bits

void MakeTexture(gcmTexture &texture, u32 size)
{
   u32 levels = 0, total = 0;
   for (u32 s = size; s; s >>= 1, ++levels)
      total += s * s * 4;
   u32 *pixels = (u32 *)VideoAlloc(total);
   texture.offset = 0;
   u32 *level = pixels;
   for (u32 s = size; s; s >>= 1)
      for (u32 i = 0; i < s * s; ++i)
         *level++ = 0xff000000u | (((i * 7) & 255) * 0x010101u & 0xffffffu) | 0x404040u;
   memset(&texture, 0, sizeof(texture));
   texture.format = GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_SWZ;
   texture.mipmap = (u8)levels;
   texture.dimension = GCM_TEXTURE_DIMS_2D;
   texture.remap = 0xaae4;
   texture.width = texture.height = size;
   texture.depth = 1;
   texture.location = GCM_LOCATION_RSX;
   texture.pitch = 0;
   texture.offset = Offset(pixels);
}

void MakeLight(gcmTexture &texture, u32 size)
{
   u8 *pixels = (u8 *)VideoAlloc(size * size);
   for (u32 i = 0; i < size * size; ++i)
      pixels[i] = (u8)(128 + (i / size & 127));
   memset(&texture, 0, sizeof(texture));
   texture.format = GCM_TEXTURE_FORMAT_B8 | GCM_TEXTURE_FORMAT_LIN;
   texture.mipmap = 1;
   texture.dimension = GCM_TEXTURE_DIMS_2D;
   texture.remap = 0xaaff;
   texture.width = texture.height = size;
   texture.depth = 1;
   texture.location = GCM_LOCATION_RSX;
   texture.pitch = size;
   texture.offset = Offset(pixels);
}

void BindVertices(u32 offset, u8 location)
{
   gcmContextData *context = Context();
   for (u8 i = 0; i < 16; ++i)
      if (i != GCM_VERTEX_ATTRIB_POS && i != GCM_VERTEX_ATTRIB_COLOR0 && i != GCM_VERTEX_ATTRIB_TEX0)
         rsxBindVertexArrayAttrib(context, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_POS, 0, offset, sizeof(sVertex), 4,
      GCM_VERTEX_DATA_TYPE_F32, location);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_COLOR0, 0, offset + 16, sizeof(sVertex), 4,
      GCM_VERTEX_DATA_TYPE_U8, location);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX0, 0, offset + 20, sizeof(sVertex), 2,
      GCM_VERTEX_DATA_TYPE_F32, location);
}

enum eFilter
{
   kNoMipmaps,
   kNearestMipmap,
   kTrilinear,
   kAnisotropic
};

void BindImage(u8 unit, eFilter filter = kTrilinear, const gcmTexture *texture = &s_image)
{
   gcmContextData *context = Context();
   rsxLoadTexture(context, unit, texture);
   rsxTextureControl(context, unit, GCM_TRUE, 0, filter == kNoMipmaps ? 0 : 12 << 8,
      filter == kAnisotropic ? GCM_TEXTURE_MAX_ANISO_4 : GCM_TEXTURE_MAX_ANISO_1);
   rsxTextureFilter(context, unit, 0,
      filter == kNoMipmaps ? GCM_TEXTURE_LINEAR :
      filter == kNearestMipmap ? GCM_TEXTURE_LINEAR_MIPMAP_NEAREST : GCM_TEXTURE_LINEAR_MIPMAP_LINEAR,
      GCM_TEXTURE_LINEAR, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
   rsxTextureWrapMode(context, unit, GCM_TEXTURE_REPEAT, GCM_TEXTURE_REPEAT, GCM_TEXTURE_REPEAT, 0,
      GCM_TEXTURE_ZFUNC_LESS, 0);
}

void Quad(sVertex *v, float x0, float y0, float x1, float y1, float z, u32 color, float repeat)
{
   const float corner[4][4] = {{x0, y0, 0, 0}, {x1, y0, repeat, 0}, {x1, y1, repeat, repeat}, {x0, y1, 0, repeat}};
   for (int i = 0; i < 4; ++i)
   {
      v[i].position[0] = corner[i][0];
      v[i].position[1] = corner[i][1];
      v[i].position[2] = z;
      v[i].position[3] = 1.0f;
      v[i].color = color;
      v[i].uv[0] = corner[i][2];
      v[i].uv[1] = corner[i][3];
   }
}

void CommonState(bool depth)
{
   gcmContextData *context = Context();
   rsxSetClearColor(context, 0xff101418);
   rsxSetClearDepthStencil(context, 0xffffff00);
   rsxClearSurface(context, GCM_CLEAR_M);
   rsxSetBlendEnable(context, GCM_FALSE);
   rsxSetCullFaceEnable(context, GCM_FALSE);
   rsxSetAlphaTestEnable(context, GCM_FALSE);
   rsxSetDepthTestEnable(context, depth ? GCM_TRUE : GCM_FALSE);
   rsxSetDepthWriteEnable(context, depth ? GCM_TRUE : GCM_FALSE);
   rsxSetDepthFunc(context, GCM_LEQUAL);
   rsxSetColorMask(context, GCM_COLOR_MASK_A | GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B);
   rsxInvalidateTextureCache(context, GCM_INVALIDATE_TEXTURE);
   rsxInvalidateVertexCache(context);
   Bind(s_vertexProgram);
}

// Time the RSX needs for the given commands, in ms.
template <class tDraw>
float MeasureGpu(tDraw draw)
{
   gcmContextData *context = Context();
   Finish();
   rsxSetTimeStamp(context, 100);
   draw();
   rsxSetWaitForIdle(context);
   rsxSetTimeStamp(context, 101);
   Finish();
   return (float)(gcmGetTimeStamp(101) - gcmGetTimeStamp(100)) * 1e-6f;
}

void GpuTests()
{
   gcmContextData *context = Context();
   BeginFrame();

   struct sCase
   {
      const char *name;
      const sFragmentProgram *program;
      float repeat;
      eFilter filter;
      bool depth;
      bool blend;
      bool frontFirst;
   } cases[] = {
      {"colour only", &s_color, 1, kNoMipmaps, false, false, false},
      {"texture, near", &s_textured, 3, kNearestMipmap, false, false, false},
      {"texture, 1.6x smaller, no mipmaps", &s_textured, 12, kNoMipmaps, false, false, false},
      {"texture, 1.6x smaller, mipmaps", &s_textured, 12, kNearestMipmap, false, false, false},
      {"texture, 1.6x smaller, trilinear", &s_textured, 12, kTrilinear, false, false, false},
      {"texture x light, near", &s_lightmapped, 3, kNearestMipmap, true, false, false},
      {"texture x light, 1.6x, trilinear", &s_lightmapped, 12, kTrilinear, true, false, false},
      {"texture x light, 1.6x, aniso 4", &s_lightmapped, 12, kAnisotropic, true, false, false},
      {"texture x light, front to back", &s_lightmapped, 12, kTrilinear, true, false, true},
      {"texture, near, blended", &s_textured, 3, kNearestMipmap, false, true, false},
   };
   for (const sCase &test : cases)
   {
      u32 caseOffset;
      sVertex *v = (sVertex *)FrameAlloc(4 * 16 * sizeof(sVertex), 128, &caseOffset);
      for (int i = 0; i < 16; ++i)
         Quad(v + i * 4, -1, -1, 1, 1, (test.frontFirst ? -0.6f + i * 0.08f : 0.6f - i * 0.08f), 0xffffffff, test.repeat);
      const float ms = MeasureGpu([&] {
         CommonState(test.depth);
         rsxSetBlendEnable(context, test.blend ? GCM_TRUE : GCM_FALSE);
         rsxSetBlendFunc(context, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA);
         rsxSetBlendEquation(context, GCM_FUNC_ADD, GCM_FUNC_ADD);
         Bind(*test.program);
         BindImage(0, test.filter);
         BindImage(1, kNoMipmaps, &s_light);
         BindVertices(caseOffset, GCM_LOCATION_CELL);
         rsxDrawVertexArray(context, GCM_TYPE_QUADS, 0, 4 * 16);
      });
      Ps3Log("[bench] 1080p layer, %-36s %.3f ms\n", test.name, ms / 16);
   }

   const float clear = MeasureGpu([&] { CommonState(true); });
   Ps3Log("[bench] clear colour and z: %.3f ms\n", clear);

   // Small triangles: vertex throughput from main and from video memory.
   const u32 kTriangles = 40000;
   u32 mainOffset;
   sVertex *small = (sVertex *)FrameAlloc(kTriangles * 3 * sizeof(sVertex), 128, &mainOffset);
   sVertex *video = (sVertex *)VideoAlloc(kTriangles * 3 * sizeof(sVertex));
   for (u32 i = 0; i < kTriangles; ++i)
   {
      const float x = (float)(i % 200) * 0.01f - 1.0f;
      const float y = (float)(i / 200) * 0.01f - 1.0f;
      for (int corner = 0; corner < 3; ++corner)
      {
         sVertex &v = small[i * 3 + corner];
         v.position[0] = x + (corner == 1 ? 0.008f : 0.0f);
         v.position[1] = y + (corner == 2 ? 0.008f : 0.0f);
         v.position[2] = 0.5f;
         v.position[3] = 1.0f;
         v.color = 0x80c0ffff;
         v.uv[0] = v.uv[1] = 0.0f;
      }
   }
   u64 start = Ps3Ticks();
   memcpy(video, small, kTriangles * 3 * sizeof(sVertex));
   const float copyMs = Ps3TicksToMs(Ps3Ticks() - start);
   Ps3Log("[bench] main to video memory (memcpy): %.0f MB/s\n",
      kTriangles * 3 * sizeof(sVertex) / 1048.576f / copyMs);
   for (int pass = 0; pass < 2; ++pass)
   {
      const float ms = MeasureGpu([&] {
         CommonState(true);
         Bind(s_color);
         BindVertices(pass ? Offset(video) : mainOffset, pass ? GCM_LOCATION_RSX : GCM_LOCATION_CELL);
         rsxDrawVertexArray(context, GCM_TYPE_TRIANGLES, 0, kTriangles * 3);
      });
      Ps3Log("[bench] %u small triangles from %s memory: %.3f ms\n", kTriangles, pass ? "video" : "main", ms);
   }

   // Draw calls: what the PPU and the RSX pay per batch.
   const u32 kDraws = 2000;
   for (int textures = 0; textures < 2; ++textures)
   {
      float cpuMs = 0;
      const float ms = MeasureGpu([&] {
         CommonState(true);
         Bind(s_textured);
         BindImage(0);
         BindVertices(Offset(video), GCM_LOCATION_RSX);
         const u64 begin = Ps3Ticks();
         for (u32 i = 0; i < kDraws; ++i)
         {
            if (textures)
               BindImage(0);
            rsxDrawVertexArray(context, GCM_TYPE_TRIANGLES, i * 30, 30);
         }
         cpuMs = Ps3TicksToMs(Ps3Ticks() - begin);
      });
      Ps3Log("[bench] %u draws of 10 triangles%s: PPU %.3f us, RSX %.3f us each\n", kDraws,
         textures ? " with a texture change" : "", cpuMs * 1000 / kDraws, ms * 1000 / kDraws);
   }
   VideoFree(video);
   EndFrame();
}

// ---- Depth formats -----------------------------------------------------------------

// Which order of two surfaces the depth buffer can still tell, and what it costs.
struct sDepthCase
{
   const char *name;
   bool isFloat, reversed;
   u32 cullFormat;
   double near;
};

// z = scale * w - offset, before the division by w.
void GetDepth(const sDepthCase &test, double &scale, double &offset)
{
   const double far = 4096.0;
   scale = test.reversed ? 0.0 : far / (far - test.near);
   offset = test.reversed ? -test.near : test.near * scale;
}

void DepthState(const sDepthCase &test)
{
   gcmContextData *context = Context();
   CommonState(true);
   rsxSetDepthFormat(context, test.isFloat ? GCM_DEPTH_FORMAT_FLOAT : GCM_DEPTH_FORMAT_FIXED);
   rsxSetZCullControl(context, test.reversed ? GCM_ZCULL_GREATER : GCM_ZCULL_LESS, test.cullFormat);
   rsxSetClearDepthStencil(context, test.reversed ? 0 : test.isFloat ? 0x7f000000 : 0xffffff00);
   rsxClearSurface(context, GCM_CLEAR_M);
   rsxSetDepthFunc(context, test.reversed ? GCM_GEQUAL : GCM_LEQUAL);
}

// A slanted wall at the distance w in one tile of the picture, "behind" times further away.
void SlantedWall(sVertex *v, const sDepthCase &test, double w, double behind, bool large, int column, int row,
   int columns, int rows, u32 color)
{
   static const double small[4][2] = {{-0.7, -0.7}, {0.7, -0.7}, {0.7, 0.7}, {-0.7, 0.7}};
   static const double big[4][2] = {{-1.5, -1.5}, {4.0, -1.5}, {4.0, 1.5}, {-1.5, 1.5}};
   double scale, offset;
   GetDepth(test, scale, offset);
   for (int i = 0; i < 4; ++i)
   {
      const double a = large ? big[i][0] : small[i][0], b = large ? big[i][1] : small[i][1];
      const double depth = w * (1.0 + 0.6 * a + 0.2 * b) * (1.0 + behind);
      const double x = w * 1.2 * a * (1.0 + behind), y = w * 0.9 * b * (1.0 + behind);
      v[i].position[0] = (f32)((x + depth * (2 * column + 1 - columns)) / columns);
      v[i].position[1] = (f32)((y + depth * (2 * row + 1 - rows)) / rows);
      v[i].position[2] = (f32)(scale * depth - offset);
      v[i].position[3] = (f32)depth;
      v[i].color = color;
      v[i].uv[0] = (f32)a;
      v[i].uv[1] = (f32)b;
   }
}

void DepthTests()
{
   gcmContextData *context = Context();
   const sDepthCase cases[] = {
      {"fixed, near 0.1", false, false, GCM_ZCULL_LONES, 0.1},
      {"fixed, near 0.002", false, false, GCM_ZCULL_LONES, 0.002},
      {"float, near 0.002", true, false, GCM_ZCULL_LONES, 0.002},
      {"float, reversed, near 0.002, msb", true, true, GCM_ZCULL_MSB, 0.002},
      {"float, reversed, near 0.002, lones", true, true, GCM_ZCULL_LONES, 0.002},
      {"float, reversed, near 0.1, msb", true, true, GCM_ZCULL_MSB, 0.1},
      {"fixed, reversed, near 0.002, msb", false, true, GCM_ZCULL_MSB, 0.002},
   };
   const double distances[] = {2, 10, 50, 200, 1000};
   const double behind[] = {1e-2, 1e-3, 3e-4, 1e-4, 3e-5};
   const int kTiles = 5;
   u32 *pixels = (u32 *)malloc(kWidth * kHeight * 4);
   if (!pixels)
      return;
   for (const sDepthCase &test : cases)
   {
      // How much of the nearer wall stays visible when the other one is drawn after it.
      int seen[2][kTiles][kTiles] = {};
      for (int pass = 0; pass < 2; ++pass)
      {
         BeginFrame();
         DepthState(test);
         Bind(s_color);
         u32 offset;
         sVertex *v = (sVertex *)FrameAlloc(kTiles * kTiles * 8 * sizeof(sVertex), 128, &offset);
         BindVertices(offset, GCM_LOCATION_CELL);
         for (int i = 0; i < kTiles * kTiles; ++i)
         {
            const int column = i % kTiles, row = i / kTiles;
            SlantedWall(v + i * 8, test, distances[row], 0.0, false, column, row, kTiles, kTiles, 0xff0000ff);
            SlantedWall(v + i * 8 + 4, test, distances[row], behind[column], true, column, row, kTiles, kTiles,
               0x00ff00ff);
            rsxSetScissor(context, (u16)(column * kWidth / kTiles), (u16)((kTiles - 1 - row) * kHeight / kTiles),
               kWidth / kTiles, kHeight / kTiles);
            rsxDrawVertexArray(context, GCM_TYPE_QUADS, i * 8, pass ? 8 : 4);
         }
         rsxSetScissor(context, 0, 0, kWidth, kHeight);
         EndFrame();
         if (!ReadScreen(pixels))
            break;
         for (u32 y = 0; y < kHeight; ++y)
            for (u32 x = 0; x < kWidth; ++x)
               if ((pixels[y * kWidth + x] & 0xffff00) == 0xff0000)
                  ++seen[pass][kTiles - 1 - y * kTiles / kHeight][x * kTiles / kWidth];
      }
      Ps3Log("[depth] %s: visible %% of a wall, 1e-2, 1e-3, 3e-4, 1e-4, 3e-5 before another one\n", test.name);
      for (int row = 0; row < kTiles; ++row)
      {
         char line[128];
         int length = snprintf(line, sizeof(line), "[depth]   distance %4.0f:", distances[row]);
         for (int column = 0; column < kTiles; ++column)
            length += snprintf(line + length, sizeof(line) - length, " %6.2f",
               100.0 * seen[1][row][column] / (seen[0][row][column] ? seen[0][row][column] : 1));
         Ps3Log("%s\n", line);
      }

      // What the early rejection is worth with this format.
      for (int frontFirst = 0; frontFirst < 2; ++frontFirst)
      {
         BeginFrame();
         u32 offset;
         double scale, shift;
         GetDepth(test, scale, shift);
         sVertex *v = (sVertex *)FrameAlloc(4 * 16 * sizeof(sVertex), 128, &offset);
         for (int i = 0; i < 16; ++i)
         {
            const double w = 5.0 * (frontFirst ? i + 1 : 16 - i);
            Quad(v + i * 4, -1, -1, 1, 1, (f32)(scale - shift / w), 0xffffffff, 12);
         }
         float clear = 0;
         const float ms = MeasureGpu([&] {
            DepthState(test);
            Bind(s_lightmapped);
            BindImage(0, kTrilinear);
            BindImage(1, kNoMipmaps, &s_light);
            BindVertices(offset, GCM_LOCATION_CELL);
            rsxDrawVertexArray(context, GCM_TYPE_QUADS, 0, 4 * 16);
         });
         clear = MeasureGpu([&] { DepthState(test); });
         Ps3Log("[depth]   16 layers %s: %.3f ms, clear %.3f ms\n", frontFirst ? "front to back" : "back to front",
            ms - clear, clear);
         EndFrame();
      }
   }
   free(pixels);
   BeginFrame();
   rsxSetDepthFormat(context, GCM_DEPTH_FORMAT_FIXED);
   rsxSetZCullControl(context, GCM_ZCULL_LESS, GCM_ZCULL_LONES);
   EndFrame();
}

void CpuTests()
{
   const u32 kSize = 8 * 1024 * 1024;
   u8 *a = (u8 *)memalign(128, kSize);
   u8 *b = (u8 *)memalign(128, kSize);
   if (!a || !b)
      return;
   memset(a, 1, kSize);
   memset(b, 2, kSize);
   u64 start = Ps3Ticks();
   memcpy(b, a, kSize);
   Ps3Log("[bench] memcpy in main memory: %.0f MB/s\n", 8.0f * 1000 / Ps3TicksToMs(Ps3Ticks() - start));
   start = Ps3Ticks();
   memcpy(b, a + 5, kSize - 128);
   Ps3Log("[bench] memcpy, source not aligned: %.0f MB/s\n", 8.0f * 1000 / Ps3TicksToMs(Ps3Ticks() - start));
   start = Ps3Ticks();
   memset(b, 0, kSize);
   Ps3Log("[bench] memset to 0: %.0f MB/s\n", 8.0f * 1000 / Ps3TicksToMs(Ps3Ticks() - start));
   start = Ps3Ticks();
   for (int i = 0; i < 100000; ++i)
      memcpy(b + (i & 1023), a + (i & 511), 20 + (i & 63));
   Ps3Log("[bench] memcpy of 20 to 83 bytes: %.0f ns\n", Ps3TicksToMs(Ps3Ticks() - start) * 10);
   // The copies must be right too.
   int wrong = 0;
   for (u32 i = 0; i < 5000; ++i)
      a[i] = (u8)(i * 31 + (i >> 8));
   for (u32 n = 0; n < 2600; n = n < 300 ? n + 1 : n + 37)
      for (u32 from = 0; from < 17; from += 4)
         for (u32 to = 0; to < 33; to += 5)
         {
            memset(b, 0xee, 3000);
            memcpy(b + 16 + to, a + from + 3, n);
            for (u32 i = 0; i < n; ++i)
               wrong += b[16 + to + i] != a[from + 3 + i];
            wrong += b[15 + to] != 0xee || b[16 + to + n] != 0xee;
            memset(b + 16 + to, (int)n, n);
            for (u32 i = 0; i < n; ++i)
               wrong += b[16 + to + i] != (u8)n;
            wrong += b[15 + to] != 0xee || b[16 + to + n] != 0xee;
         }
   Ps3Log("[bench] memcpy and memset check: %d wrong bytes\n", wrong);

   // Pointer chase through 16 MB: one L2 miss per step.
   const u32 kSteps = 65536;
   u32 *chain = (u32 *)a;
   for (u32 i = 0; i < kSteps; ++i)
      chain[i * 32] = ((i * 40503u + 12345u) & (kSteps - 1)) * 32;
   u32 position = 0;
   start = Ps3Ticks();
   for (u32 i = 0; i < kSteps; ++i)
      position = chain[position];
   Ps3Log("[bench] memory latency: %.0f ns (%u)\n", Ps3TicksToMs(Ps3Ticks() - start) * 1e6f / kSteps, position & 1);

   volatile float input = 2.0f;
   float sum = 0;
   start = Ps3Ticks();
   for (int i = 0; i < 1000000; ++i)
      sum += sqrtf(input + (float)i);
   Ps3Log("[bench] sqrtf: %.1f ns (%f)\n", Ps3TicksToMs(Ps3Ticks() - start), sum);
   start = Ps3Ticks();
   int count = 0;
   for (int i = 0; i < 200000; ++i)
   {
      void *p = malloc(16 + (i & 127));
      count += p != NULL;
      free(p);
   }
   Ps3Log("[bench] malloc and free: %.0f ns (%d)\n", Ps3TicksToMs(Ps3Ticks() - start) * 1e6f / 200000, count);
   free(a);
   free(b);
}

// ---- Unaligned memory accesses ------------------------------------------------------
// The original's file structures are packed for the x86. Which accesses does the
// processor do by itself, which ones cost time, and which ones end the thread?

const char *const kAccessNames[] = { "lhz", "lwz", "ld", "lfs", "lfd", "sth", "stw", "std", "stfs", "stfd" };

struct sAccess
{
   int kind;
   char *address;
   volatile bool done;
   volatile u32 cycles; // for 256 accesses
};

inline void Access(int kind, char *p)
{
   u64 number = 0;
   double value = 0;
   switch (kind)
   {
      case 0: __asm__ volatile("lhz %0,0(%1)" : "=r"(number) : "b"(p) : "memory"); break;
      case 1: __asm__ volatile("lwz %0,0(%1)" : "=r"(number) : "b"(p) : "memory"); break;
      // The offset of ld and std has to be a multiple of 4, the address does not.
      case 2: __asm__ volatile("ld %0,0(%1)" : "=r"(number) : "b"(p) : "memory"); break;
      case 3: __asm__ volatile("lfs %0,0(%1)" : "=f"(value) : "b"(p) : "memory"); break;
      case 4: __asm__ volatile("lfd %0,0(%1)" : "=d"(value) : "b"(p) : "memory"); break;
      case 5: __asm__ volatile("sth %0,0(%1)" : : "r"(number), "b"(p) : "memory"); break;
      case 6: __asm__ volatile("stw %0,0(%1)" : : "r"(number), "b"(p) : "memory"); break;
      case 7: __asm__ volatile("std %0,0(%1)" : : "r"(number), "b"(p) : "memory"); break;
      case 8: __asm__ volatile("stfs %0,0(%1)" : : "f"(value), "b"(p) : "memory"); break;
      case 9: __asm__ volatile("stfd %0,0(%1)" : : "d"(value), "b"(p) : "memory"); break;
   }
}

void AccessThread(void *argument)
{
   sAccess *access = (sAccess *)argument;
   Access(access->kind, access->address);
   access->done = true;
   const u64 start = Ps3Ticks();
   for (int i = 0; i < 4096; ++i)
      Access(access->kind, access->address);
   access->cycles = (u32)((Ps3Ticks() - start) * 40 / 4096); // 3.2 GHz / 79.8 MHz
   access->done = true;
}

void AlignmentTest(char *memory, const char *name)
{
   static const int offsets[] = { 0, 1, 2, 4, 6, 30, 126, 127, 4094, 65534 };
   if (!memory)
      return;
   memset(memory, 0, 2 * 65536);
   for (int kind = 0; kind < (int)(sizeof(kAccessNames) / sizeof(kAccessNames[0])); ++kind)
   {
      char line[256];
      int length = snprintf(line, sizeof(line), "[align] %s %-4s", name, kAccessNames[kind]);
      for (int offset : offsets)
      {
         static sAccess access;
         access = { kind, memory + offset, false, 0 };
         const u64 thread = ps3::StartThread(AccessThread, &access, 1000, 65536, "access");
         ps3::JoinThread(thread);
         if (access.done && access.cycles)
            length += snprintf(line + length, sizeof(line) - length, "  +%d: %u", offset, access.cycles);
         else
            length += snprintf(line + length, sizeof(line) - length, "  +%d: ENDS", offset);
      }
      Ps3Log("%s\n", line);
   }
}

// memcpy and memset into video memory, where a store has to be aligned.
struct sVideoCopy
{
   u8 *video;
   volatile int wrong;
   volatile bool done;
};

void VideoCopyThread(void *argument)
{
   sVideoCopy *test = (sVideoCopy *)argument;
   static u8 source[256] __attribute__((aligned(16))), seen[256] __attribute__((aligned(16)));
   for (u32 i = 0; i < sizeof(source); ++i)
      source[i] = (u8)(i * 7 + 1);
   int wrong = 0;
   for (u32 size = 0; size < 150; size = size < 70 ? size + 1 : size + 13)
      for (u32 to = 0; to < 17; ++to)
         for (u32 from = 0; from < 16; from += 5)
         {
            memset(test->video, 0xee, sizeof(seen));
            memcpy(test->video + 16 + to, source + from, size);
            memcpy(seen, test->video, sizeof(seen));
            for (u32 i = 0; i < size; ++i)
               wrong += seen[16 + to + i] != source[from + i];
            wrong += seen[15 + to] != 0xee || seen[16 + to + size] != 0xee;
            memset(test->video + 16 + to, (int)size, size);
            memcpy(seen, test->video, sizeof(seen));
            for (u32 i = 0; i < size; ++i)
               wrong += seen[16 + to + i] != (u8)size;
            wrong += seen[15 + to] != 0xee || seen[16 + to + size] != 0xee;
         }
   test->wrong = wrong;
   test->done = true;
}

void VideoMemoryTest()
{
   char *memory = (char *)VideoAlloc(2 * 65536, 65536);
   if (!memory)
      return;
   static sVideoCopy test;
   test = { (u8 *)memory, 0, false };
   const u64 thread = ps3::StartThread(VideoCopyThread, &test, 1000, 65536, "copy");
   ps3::JoinThread(thread);
   if (test.done)
      Ps3Log("[bench] memcpy and memset to video memory: %d wrong bytes\n", test.wrong);
   else
      Ps3Log("[bench] memcpy or memset to video memory ENDS the thread\n");
   AlignmentTest(memory, "video");
   VideoFree(memory);
}

bool SaveScreen(const char *name)
{
   u32 *pixels = (u32 *)malloc(kWidth * kHeight * 4);
   if (!pixels)
      return false;
   bool ok = ReadScreen(pixels);
   if (ok)
   {
      FILE *file = fopen(name, "wb");
      ok = file != NULL;
      if (file)
      {
         fprintf(file, "P6 %u %u 255\n", kWidth, kHeight);
         u8 line[kWidth * 3];
         for (u32 y = 0; y < kHeight; ++y)
         {
            for (u32 x = 0; x < kWidth; ++x)
            {
               const u32 pixel = pixels[y * kWidth + x];
               line[x * 3] = (u8)(pixel >> 16);
               line[x * 3 + 1] = (u8)(pixel >> 8);
               line[x * 3 + 2] = (u8)pixel;
            }
            fwrite(line, 1, sizeof(line), file);
         }
         fclose(file);
      }
   }
   free(pixels);
   Ps3Log("[shot] %s: %s\n", name, ok ? "written" : "failed");
   return ok;
}

} // namespace

int main(int argc, const char **argv)
{
   Ps3LogInit(PS3_USR_DIR "/hwtest.log");
   Ps3CrashInit();
   Ps3SystemInit();
   Ps3Log("[main] hardware test, built " __DATE__ " " __TIME__ ", %d arguments, %s\n", argc, argc ? argv[0] : "");
   Ps3Log("[main] pointer %u bytes, long %u, free memory %u MB\n", (unsigned)sizeof(void *),
      (unsigned)sizeof(long), Ps3FreeMemory() >> 20);
   if (!Init(16 * 1024 * 1024))
      Ps3Fatal("no graphics");
   if (!DebugTextInit())
      Ps3Fatal("no debug text");
   ioPadInit(7);
   ioPadSetPortSetting(0, PAD_SETTINGS_PRESS_ON);
   Ps3Log("[main] free: main %u MB, video %u MB\n", Ps3FreeMemory() >> 20, VideoFreeBytes() >> 20);

   s_vertexProgram = LoadVertexProgram(basic_vpo);
   s_color = LoadFragmentProgram(basic_color_fpo);
   s_textured = LoadFragmentProgram(basic_texture_fpo);
   s_lightmapped = LoadFragmentProgram(test_lightmap_fpo);
   MakeTexture(s_image, 256);
   MakeLight(s_light, 256);
   CpuTests();
   GpuTests();

   padData pad;
   memset(&pad, 0, sizeof(pad));
   int seconds = 0;
   int limit = 0; // 0: until the user leaves
   u64 second = Ps3Ticks();
   u32 frames = 0, late = 0;
   float longest = 0, waited = 0, gpu = 0;
   char line[256];
   bool run = true;
   for (u32 frame = 0; run && Ps3SystemPoll(); ++frame)
   {
      while (Ps3ConsoleRead(line, sizeof(line)))
      {
         Ps3Log("[cmd] %s\n", line);
         if (!strcmp(line, "quit"))
            run = false;
         else if (!strncmp(line, "limit ", 6))
            limit = atoi(line + 6);
         else if (!strcmp(line, "crash"))
            *(volatile int *)16 = 1;
         else if (!strcmp(line, "sound") || !strcmp(line, "sound loud"))
            TestSound(line[5] != 0);
         else if (!strcmp(line, "align"))
         {
            char *memory = (char *)memalign(65536, 2 * 65536);
            AlignmentTest(memory, "main");
            free(memory);
            VideoMemoryTest();
         }
         else if (!strcmp(line, "depth"))
            DepthTests();
         else if (!strcmp(line, "shot"))
            SaveScreen(PS3_USR_DIR "/shot.ppm");
      }
      padInfo2 info;
      ioPadGetInfo2(&info);
      if (info.port_status[0])
      {
         padData fresh;
         if (ioPadGetData(0, &fresh) == 0 && fresh.len > 0)
            pad = fresh;
      }

      BeginFrame();
      gcmContextData *context = Context();
      CommonState(true);
      Bind(s_textured);
      BindImage(0);
      u32 offset;
      sVertex *v = (sVertex *)FrameAlloc(4 * 4 * sizeof(sVertex), 128, &offset);
      // A moving bar shows uneven frames and tearing.
      const float bar = (float)(frame % 240) / 120.0f - 1.0f;
      Quad(v, bar, 0.2f, bar + 0.03f, 0.9f, 0.5f, 0xffffffff, 1.0f);
      Quad(v + 4, -0.9f, -0.9f, -0.5f, -0.2f, 0.5f, 0xffc080ff, 4.0f);
      BindVertices(offset, GCM_LOCATION_CELL);
      rsxDrawVertexArray(context, GCM_TYPE_QUADS, 0, 8);
      const sFrameTimes times = LastTimes();
      DebugText(80, 60, 3, 0xffffffff, "Thief Gold PS3 - hardware test");
      DebugText(80, 130, 2, 0xffd080ff, "1920x1080  frame %u  PPU %.2f ms  RSX %.2f ms  waited %.2f ms", frame,
         times.cpuMs, times.gpuMs, times.waitMs);
      DebugText(800, 700, 2, 0xc0ffc0ff,
         "pad %s\nleft stick  %3u %3u\nright stick %3u %3u\nL2 %3u  R2 %3u\nbuttons %02x %02x",
         info.port_status[0] ? "connected" : "missing", pad.ANA_L_H, pad.ANA_L_V, pad.ANA_R_H, pad.ANA_R_V,
         pad.PRE_L2, pad.PRE_R2, pad.button[2] & 255, pad.button[3] & 255);
      DebugText(80, 1000, 2, 0x808080ff, "PS button, Quit game: back to the XMB");
      DebugTextFlush();
      EndFrame();

      ++frames;
      waited += times.waitMs;
      gpu += times.gpuMs;
      if (times.vblanks > 1)
         ++late;
      if (times.cpuMs > longest)
         longest = times.cpuMs;
      if (Ps3Ticks() - second >= PS3_TIMEBASE_HZ)
      {
         ++seconds;
         if (seconds <= 4 || seconds % 10 == 0)
         Ps3Log("[frames] %u fps, late %u, PPU max %.2f ms, waited avg %.2f ms, RSX avg %.2f ms\n", frames, late,
            longest, waited / frames, gpu / frames);
         second = Ps3Ticks();
         frames = late = 0;
         longest = waited = gpu = 0;
         if (seconds == 3)
            SaveScreen(PS3_USR_DIR "/shot.ppm");
         if (limit && seconds >= limit)
            run = false;
      }
   }
   Ps3Log("[main] end\n");
   Shutdown();
   ioPadEnd();
   Ps3LogShutdown();
   return 0;
}
