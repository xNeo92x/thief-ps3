#include "debug_text.h"

#include "debug_font.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

extern "C" const u8 basic_vpo[];
extern "C" const u8 basic_texture_fpo[];

namespace rsx
{
namespace
{

struct sVertex
{
   f32 position[4];
   u32 color;
   f32 uv[2];
};

constexpr u32 kMaxVertices = 8192;
constexpr u32 kAtlasWidth = 128;
constexpr u32 kAtlasHeight = 128;

sVertexProgram s_vertexProgram;
sFragmentProgram s_fragmentProgram;
gcmTexture s_texture;
sVertex *s_vertices;
u32 s_verticesOffset;
u32 s_count;
u32 s_frame;

} // namespace

bool DebugTextInit()
{
   s_vertexProgram = LoadVertexProgram(basic_vpo);
   s_fragmentProgram = LoadFragmentProgram(basic_texture_fpo);
   u8 *atlas = (u8 *)VideoAlloc(kAtlasWidth * kAtlasHeight);
   if (!atlas)
      return false;
   memset(atlas, 0, kAtlasWidth * kAtlasHeight);
   for (u32 glyph = 0; glyph < 96; ++glyph)
      for (u32 y = 0; y < 16; ++y)
         for (u32 x = 0; x < 8; ++x)
            if (g_debugFont[glyph][y] & (0x80 >> x))
               atlas[(glyph / 16 * 16 + y) * kAtlasWidth + glyph % 16 * 8 + x] = 255;

   memset(&s_texture, 0, sizeof(s_texture));
   s_texture.format = GCM_TEXTURE_FORMAT_B8 | GCM_TEXTURE_FORMAT_LIN;
   s_texture.mipmap = 1;
   s_texture.dimension = GCM_TEXTURE_DIMS_2D;
   s_texture.cubemap = GCM_FALSE;
   // White, the font in alpha.
   s_texture.remap = (GCM_TEXTURE_REMAP_TYPE_ONE << GCM_TEXTURE_REMAP_TYPE_R_SHIFT) |
      (GCM_TEXTURE_REMAP_TYPE_ONE << GCM_TEXTURE_REMAP_TYPE_G_SHIFT) |
      (GCM_TEXTURE_REMAP_TYPE_ONE << GCM_TEXTURE_REMAP_TYPE_B_SHIFT) |
      (GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT) |
      (GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_A_SHIFT);
   s_texture.width = kAtlasWidth;
   s_texture.height = kAtlasHeight;
   s_texture.depth = 1;
   s_texture.location = GCM_LOCATION_RSX;
   s_texture.pitch = kAtlasWidth;
   s_texture.offset = Offset(atlas);
   return true;
}

void DebugText(float x, float y, float size, u32 rgba, const char *format, ...)
{
   char text[512];
   va_list arguments;
   va_start(arguments, format);
   vsnprintf(text, sizeof(text), format, arguments);
   va_end(arguments);

   if (s_frame != FrameNumber() || !s_vertices)
   {
      s_frame = FrameNumber();
      s_count = 0;
      s_vertices = (sVertex *)FrameAlloc(kMaxVertices * sizeof(sVertex), 128, &s_verticesOffset);
      if (!s_vertices)
         return;
   }
   const float left = x;
   for (const char *c = text; *c && s_count + 4 <= kMaxVertices; ++c)
   {
      if (*c == '\n')
      {
         x = left;
         y += 17 * size;
         continue;
      }
      const u32 glyph = (u8)*c >= 32 && (u8)*c < 128 ? (u8)*c - 32 : 95;
      if (glyph)
      {
         const float u = (float)(glyph % 16 * 8) / kAtlasWidth;
         const float v = (float)(glyph / 16 * 16) / kAtlasHeight;
         sVertex *vertex = s_vertices + s_count;
         for (int corner = 0; corner < 4; ++corner)
         {
            const float right = corner == 1 || corner == 2 ? 1.0f : 0.0f;
            const float down = corner >= 2 ? 1.0f : 0.0f;
            vertex[corner].position[0] = (x + right * 8 * size) * (2.0f / kWidth) - 1.0f;
            vertex[corner].position[1] = 1.0f - (y + down * 16 * size) * (2.0f / kHeight);
            vertex[corner].position[2] = 0.0f;
            vertex[corner].position[3] = 1.0f;
            vertex[corner].color = rgba;
            vertex[corner].uv[0] = u + right * 8.0f / kAtlasWidth;
            vertex[corner].uv[1] = v + down * 16.0f / kAtlasHeight;
         }
         s_count += 4;
      }
      x += 8 * size;
   }
}

void DebugTextFlush()
{
   if (s_frame != FrameNumber() || !s_vertices || !s_count)
      return;
   gcmContextData *context = Context();
   rsxInvalidateVertexCache(context);
   Bind(s_vertexProgram);
   Bind(s_fragmentProgram);
   rsxSetDepthTestEnable(context, GCM_FALSE);
   rsxSetDepthWriteEnable(context, GCM_FALSE);
   rsxSetCullFaceEnable(context, GCM_FALSE);
   rsxSetAlphaTestEnable(context, GCM_FALSE);
   rsxSetBlendEnable(context, GCM_TRUE);
   rsxSetBlendFunc(context, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA);
   rsxSetBlendEquation(context, GCM_FUNC_ADD, GCM_FUNC_ADD);
   rsxInvalidateTextureCache(context, GCM_INVALIDATE_TEXTURE);
   rsxLoadTexture(context, 0, &s_texture);
   rsxTextureControl(context, 0, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
   rsxTextureFilter(context, 0, 0, GCM_TEXTURE_NEAREST, GCM_TEXTURE_NEAREST, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
   rsxTextureWrapMode(context, 0, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
      GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
   for (u8 i = 0; i < 16; ++i)
      if (i != GCM_VERTEX_ATTRIB_POS && i != GCM_VERTEX_ATTRIB_COLOR0 && i != GCM_VERTEX_ATTRIB_TEX0)
         rsxBindVertexArrayAttrib(context, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_POS, 0, s_verticesOffset, sizeof(sVertex), 4,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_COLOR0, 0, s_verticesOffset + 16, sizeof(sVertex), 4,
      GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX0, 0, s_verticesOffset + 20, sizeof(sVertex), 2,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_CELL);
   rsxDrawVertexArray(context, GCM_TYPE_QUADS, 0, s_count);
   s_vertices = NULL;
}

} // namespace rsx
