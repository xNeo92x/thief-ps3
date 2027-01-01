// The RSX side of the world: see ps3_scene.h.
#include "ps3_scene.h"
#include "ps3_render.h"

#include <ps3_base.h>
#include <rsx_device.h>

#include <math.h>
#include <string.h>

extern "C" const u8 world_vpo[];
extern "C" const u8 world_fpo[];
extern "C" const u8 world_fog_fpo[];
extern "C" const u8 sky_vpo[];
extern "C" const u8 sky_fpo[];

namespace
{

using namespace rsx;

bool s_ready;
sVertexProgram s_worldVertex, s_skyVertex;
sFragmentProgram s_worldPixel[2]; // without and with fog
sFragmentProgram s_skyPixel;

struct sConstants
{
   const rsxProgramConst *camera, *viewX, *viewY, *viewZ, *depth, *fog;
   const rsxProgramConst *uvScale, *flowU, *flowV; // world
   const rsxProgramConst *cubeScale;               // sky
} s_world, s_sky;

void *s_vertices;
u32 s_vertexOffset;
u32 *s_atlas;
gcmTexture s_atlasTexture;
void *s_black; // a cube of 8x8 texels
gcmTexture s_blackTexture, s_blackCube;
void *s_cube;
gcmTexture s_cubeTexture;

sPs3View s_view;
int s_near;

// The distance of the sky's cube.
constexpr float kCubeDistance = 1200.0f;

void InitTexture(gcmTexture &texture, const void *memory, u32 format, int width, int height, u32 pitch)
{
   memset(&texture, 0, sizeof(texture));
   texture.format = (u8)format;
   texture.mipmap = 1;
   texture.dimension = GCM_TEXTURE_DIMS_2D;
   texture.cubemap = GCM_FALSE;
   texture.remap = 0xaae4;
   texture.width = (u16)width;
   texture.height = (u16)height;
   texture.depth = 1;
   texture.location = GCM_LOCATION_RSX;
   texture.pitch = pitch;
   texture.offset = Offset(memory);
}

void Load(u8 unit, const gcmTexture &texture)
{
   gcmContextData *context = Context();
   rsxLoadTexture(context, unit, &texture);
   rsxTextureControl(context, unit, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
   rsxTextureFilter(context, unit, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
   rsxTextureWrapMode(context, unit, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE,
      GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
}

void Set(const sVertexProgram &program, const rsxProgramConst *constant, float x, float y, float z, float w)
{
   if (!constant)
      return;
   const f32 value[4] = {x, y, z, w};
   rsxSetVertexProgramParameter(Context(), program.program, constant, value);
}

void Find(const sVertexProgram &program, sConstants &constants)
{
   const auto find = [&](const char *name) { return rsxVertexProgramGetConst(program.program, name); };
   constants.camera = find("camera");
   constants.viewX = find("viewX");
   constants.viewY = find("viewY");
   constants.viewZ = find("viewZ");
   constants.depth = find("depth");
   constants.fog = find("fog");
   constants.uvScale = find("uvScale");
   constants.flowU = find("flowU");
   constants.flowV = find("flowV");
   constants.cubeScale = find("cubeScale");
}

bool InitScene()
{
   if (s_ready)
      return true;
   s_worldVertex = LoadVertexProgram(world_vpo);
   s_skyVertex = LoadVertexProgram(sky_vpo);
   Find(s_worldVertex, s_world);
   Find(s_skyVertex, s_sky);
   s_worldPixel[0] = LoadFragmentProgram(world_fpo);
   s_worldPixel[1] = LoadFragmentProgram(world_fog_fpo);
   s_skyPixel = LoadFragmentProgram(sky_fpo);
   s_black = VideoAlloc(6 * 8 * 8 * 4);
   if (!s_black)
      return false;
   for (int i = 0; i < 6 * 8 * 8; ++i)
      ((vu32 *)s_black)[i] = 0xff000000;
   InitTexture(s_blackTexture, s_black, GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN, 8, 8, 64);
   InitTexture(s_blackCube, s_black, GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_SWZ, 8, 8, 0);
   s_blackCube.cubemap = GCM_TRUE;
   s_ready = true;
   return true;
}

// Program, camera and vertices.
void Use(const sVertexProgram &program, const sConstants &constants, float fogScale)
{
   gcmContextData *context = Context();
   const sPs3View &view = s_view;
   Bind(program);
   Set(program, constants.camera, view.position[0], view.position[1], view.position[2], 0.0f);
   Set(program, constants.viewX, view.right[0], view.right[1], view.right[2], 0.0f);
   Set(program, constants.viewY, view.up[0], view.up[1], view.up[2], 0.0f);
   Set(program, constants.viewZ, view.forward[0], view.forward[1], view.forward[2], 0.0f);
   Set(program, constants.depth, view.depthScale, view.depthOffset, 0.0f, 0.0f);
   Set(program, constants.fog, view.fogColor[0], view.fogColor[1], view.fogColor[2], fogScale);
   for (u8 i = 0; i < 16; ++i)
      if (i != GCM_VERTEX_ATTRIB_POS && i != GCM_VERTEX_ATTRIB_TEX0 && i != GCM_VERTEX_ATTRIB_TEX1)
         rsxBindVertexArrayAttrib(context, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_POS, 0, s_vertexOffset, sizeof(sPs3WorldVertex), 3,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX0, 0, s_vertexOffset + 12, sizeof(sPs3WorldVertex), 2,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX1, 0, s_vertexOffset + 20, sizeof(sPs3WorldVertex), 2,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxSetFrontFace(context, GCM_FRONTFACE_CCW);
   rsxSetCullFace(context, GCM_CULL_BACK);
   rsxSetCullFaceEnable(context, GCM_TRUE);
   rsxSetBlendEnable(context, GCM_FALSE);
   rsxSetAlphaTestEnable(context, GCM_FALSE);
   rsxSetAlphaFunc(context, GCM_GEQUAL, 128);
   rsxSetColorMask(context, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
   rsxSetDepthTestEnable(context, GCM_TRUE);
   // Nearer cells are drawn first and win when the depth is the same.
   rsxSetDepthFunc(context, GCM_LESS);
   rsxSetDepthWriteEnable(context, GCM_TRUE);
}

// Back to what the other programs expect.
void Leave()
{
   gcmContextData *context = Context();
   rsxSetCullFaceEnable(context, GCM_FALSE);
}

u32 CountVertices(const u32 *ranges, int count)
{
   u32 vertices = (u32)count;
   for (int i = 0; i < count; ++i)
      vertices += ranges[i] >> 24;
   return vertices;
}

void SetMapping(const sPs3WorldBatch &batch)
{
   static const float none[2][4] = {};
   const float (*flow)[4] = batch.flow ? batch.flow : none;
   Set(s_worldVertex, s_world.uvScale, batch.flow ? 0.0f : batch.uvScale[0], batch.flow ? 0.0f : batch.uvScale[1],
      0.0f, 0.0f);
   Set(s_worldVertex, s_world.flowU, flow[0][0], flow[0][1], flow[0][2], flow[0][3]);
   Set(s_worldVertex, s_world.flowV, flow[1][0], flow[1][1], flow[1][2], flow[1][3]);
}

} // namespace

int Ps3SceneCreateWorld(const sPs3WorldVertex *vertices, int count, int atlasWidth, int atlasHeight)
{
   if (!InitScene())
      return 0;
   Ps3SceneFreeWorld();
   const u32 bytes = (u32)count * sizeof(*vertices), atlasBytes = (u32)atlasWidth * atlasHeight * 4;
   s_vertices = VideoAlloc(bytes);
   s_atlas = (u32 *)VideoAlloc(atlasBytes);
   if (!s_vertices || !s_atlas)
   {
      Ps3Log("[scene] no video memory for the world: %u KB and %u KB\n", bytes >> 10, atlasBytes >> 10);
      Ps3SceneFreeWorld();
      return 0;
   }
   memcpy(s_vertices, vertices, bytes);
   s_vertexOffset = Offset(s_vertices);
   InitTexture(s_atlasTexture, s_atlas, GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN, atlasWidth, atlasHeight,
      (u32)atlasWidth * 4);
   // The bytes are R, G, B and nothing.
   s_atlasTexture.remap = GCM_TEXTURE_REMAP_MODE(GCM_TEXTURE_REMAP_ORDER_XYXY, GCM_TEXTURE_REMAP_COLOR_A,
      GCM_TEXTURE_REMAP_COLOR_A, GCM_TEXTURE_REMAP_COLOR_R, GCM_TEXTURE_REMAP_COLOR_G, GCM_TEXTURE_REMAP_TYPE_ONE,
      GCM_TEXTURE_REMAP_TYPE_REMAP, GCM_TEXTURE_REMAP_TYPE_REMAP, GCM_TEXTURE_REMAP_TYPE_REMAP);
   return 1;
}

void Ps3SceneWriteLight(int x, int y, const unsigned char *texels, int width, int height, int row)
{
   u32 line[256 + 2];
   if (!s_atlas || width <= 0 || height <= 0 || width > 256)
      return;
   const int pitch = s_atlasTexture.width;
   u32 *target = s_atlas + y * pitch + x;
   const u8 *source = texels;
   for (int i = -1; i <= height; ++i, target += pitch)
   {
      memcpy(line + 1, source, (size_t)width * 4);
      line[0] = line[1];
      line[width + 1] = line[width];
      memcpy(target, line, (size_t)(width + 2) * 4);
      if (i >= 0 && i < height - 1)
         source += row * 4;
   }
}

void Ps3SceneFreeWorld(void)
{
   VideoFree(s_vertices);
   VideoFree(s_atlas);
   VideoFree(s_cube);
   s_vertices = NULL;
   s_atlas = NULL;
   s_cube = NULL;
}

int Ps3SceneCreateSky(const unsigned char *const faces[6], int size)
{
   if (!InitScene() || size < 8 || size & (size - 1))
      return 0;
   VideoFree(s_cube);
   const u32 faceBytes = (u32)size * size * 4;
   s_cube = VideoAlloc(faceBytes * 6);
   if (!s_cube)
      return 0;
   u32 *target = (u32 *)s_cube;
   for (int face = 0; face < 6; ++face, target += size * size)
      for (int y = 0; y < size; ++y)
         for (int x = 0; x < size; ++x)
         {
            // The bits of x and y alternate.
            u32 place = 0;
            for (int bit = 0; 1 << bit < size; ++bit)
               place |= (u32)(x >> bit & 1) << (bit * 2) | (u32)(y >> bit & 1) << (bit * 2 + 1);
            const u8 *texel = faces[face] ? faces[face] + (y * size + x) * 4 : NULL;
            target[place] = texel ? 0xff000000u | (u32)texel[0] << 16 | (u32)texel[1] << 8 | texel[2] : 0xff000000u;
         }
   InitTexture(s_cubeTexture, s_cube, GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_SWZ, size, size, 0);
   s_cubeTexture.cubemap = GCM_TRUE;
   return 1;
}

int Ps3SceneBegin(const sPs3View *view, int near)
{
   if (!s_vertices || !Ps3RenderBeginDirect(&s_worldVertex))
      return 0;
   s_view = *view;
   if (near)
   {
      s_view.depthScale = PS3_NEAR_DEPTH_SCALE;
      s_view.depthOffset = PS3_NEAR_DEPTH_OFFSET;
   }
   if (near || s_near)
      Ps3RenderSetDepthLayer(near ? kPs3DepthNear : kPs3DepthScene);
   s_near = near;
   return 1;
}

void Ps3SceneDrawWorld(const sPs3WorldBatch *batches, int count)
{
   if (!count)
      return;
   gcmContextData *context = Context();
   Use(s_worldVertex, s_world, s_view.fogDistance > 0.0f ? 1.0f / s_view.fogDistance : 0.0f);
   Load(1, s_atlasTexture);
   int program = -1, cutout = 0;
   bool flow = true;
   float uvScale[2] = {0.0f, 0.0f};
   u32 draws = 0, vertices = 0;
   for (int i = 0; i < count; ++i)
   {
      const sPs3WorldBatch &batch = batches[i];
      if (program != batch.fog)
      {
         program = batch.fog;
         Bind(s_worldPixel[program ? 1 : 0]);
      }
      if (cutout != batch.cutout)
      {
         cutout = batch.cutout;
         rsxSetAlphaTestEnable(context, cutout);
      }
      if (flow || batch.flow || uvScale[0] != batch.uvScale[0] || uvScale[1] != batch.uvScale[1])
      {
         SetMapping(batch);
         flow = batch.flow != NULL;
         uvScale[0] = batch.uvScale[0];
         uvScale[1] = batch.uvScale[1];
      }
      if (batch.texture)
         Ps3RenderBindTexture(0, batch.texture, true);
      else
         Load(0, s_blackTexture);
      DrawRanges(GCM_TYPE_TRIANGLES, batch.ranges, (u32)batch.count);
      ++draws;
      vertices += CountVertices(batch.ranges, batch.count);
   }
   Leave();
   Ps3RenderCountDraws(draws, vertices);
}

void Ps3SceneDrawSky(const unsigned *ranges, int count, int fog, int cube)
{
   if (!count)
      return;
   gcmContextData *context = Context();
   Use(s_skyVertex, s_sky, fog && s_view.fogDistance > 0.0f ? kCubeDistance / s_view.fogDistance : 0.0f);
   Bind(s_skyPixel);
   const gcmTexture &texture = cube && s_cube ? s_cubeTexture : s_blackCube;
   Load(0, texture);
   Set(s_skyVertex, s_sky.cubeScale, 1.0f - 1.0f / (float)texture.width, 0.0f, 0.0f, 0.0f);
   // First the polygons with their own depth. The stencil marks what is seen of them.
   rsxSetStencilTestEnable(context, GCM_TRUE);
   rsxSetStencilMask(context, 0xff);
   rsxSetStencilFunc(context, GCM_ALWAYS, 1, 0xff);
   rsxSetStencilOp(context, GCM_KEEP, GCM_KEEP, GCM_REPLACE);
   DrawRanges(GCM_TYPE_TRIANGLES, ranges, (u32)count);
   // Then these pixels get the greatest depth: objects may be behind the polygons.
   Set(s_skyVertex, s_sky.depth, 1.0f, 0.0f, 0.0f, 0.0f);
   rsxSetColorMask(context, 0);
   rsxSetDepthFunc(context, GCM_ALWAYS);
   rsxSetStencilFunc(context, GCM_EQUAL, 1, 0xff);
   rsxSetStencilOp(context, GCM_KEEP, GCM_KEEP, GCM_ZERO);
   DrawRanges(GCM_TYPE_TRIANGLES, ranges, (u32)count);
   rsxSetStencilTestEnable(context, GCM_FALSE);
   rsxSetColorMask(context, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
   Leave();
   Ps3RenderCountDraws(2, CountVertices(ranges, count) * 2);
}

void Ps3SceneDrawWater(const sPs3WorldBatch *batch)
{
   gcmContextData *context = Context();
   if (!batch->texture)
      return;
   Use(s_worldVertex, s_world, s_view.fogDistance > 0.0f ? 1.0f / s_view.fogDistance : 0.0f);
   Load(1, s_atlasTexture);
   Bind(s_worldPixel[batch->fog ? 1 : 0]);
   SetMapping(*batch);
   rsxSetDepthWriteEnable(context, GCM_FALSE);
   rsxSetBlendEnable(context, GCM_TRUE);
   rsxSetBlendEquation(context, GCM_FUNC_ADD, GCM_FUNC_ADD);
   rsxSetBlendFunc(context, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_ONE, GCM_ONE_MINUS_SRC_ALPHA);
   Ps3RenderBindTexture(0, batch->texture, true);
   DrawRanges(GCM_TYPE_TRIANGLES, batch->ranges, (u32)batch->count);
   Leave();
   Ps3RenderCountDraws(1, CountVertices(batch->ranges, batch->count));
}
