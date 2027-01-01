// The RSX side of the models: see ps3_mesh.h.
#include "ps3_mesh.h"
#include "ps3_render.h"

#include <ps3_base.h>
#include <rsx_device.h>

#include <math.h>
#include <stddef.h>
#include <string.h>

extern "C" const u8 model_vpo[];
extern "C" const u8 model_fpo[];
extern "C" const u8 sprite_vpo[];
extern "C" const u8 sprite_fpo[];

using namespace rsx;

struct sPs3Mesh
{
   void *memory;
   u32 vertices, indices; // offsets
};

namespace
{

struct sProgram
{
   sVertexProgram vertex;
   sFragmentProgram pixel;
   u32 view;       // register of its constants
   u32 attributes; // a bit for each vertex array it reads
};

bool s_ready;
sProgram s_models, s_sprites;
u32 s_shapeConst, s_lightConst, s_partConst, s_groupConst; // registers
gcmTexture s_whiteTexture, s_discTexture;
u32 s_corners; // offset

u32 s_spriteOffset;

// What the RSX was told last, as long as nobody else draws.
unsigned s_number;
const sProgram *s_program;
sPs3MeshState s_state;
const sPs3Mesh *s_mesh;
const void *s_texture;
int s_cutout;
bool s_blend;

u32 FindConstant(const sProgram &program, const char *name)
{
   const rsxProgramConst *constant = rsxVertexProgramGetConst(program.vertex.program, name);
   if (!constant)
      Ps3Log("[mesh] no constant %s\n", name);
   return constant ? constant->index : 0;
}

void SetProgram(sProgram &program, const u8 *vertex, const u8 *pixel, u32 attributes)
{
   program.vertex = LoadVertexProgram(vertex);
   program.pixel = LoadFragmentProgram(pixel);
   program.view = FindConstant(program, "view[0]");
   program.attributes = attributes;
}

void SetTexture(gcmTexture &texture, const u32 *pixels, u32 size)
{
   memset(&texture, 0, sizeof(texture));
   texture.format = GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN;
   texture.mipmap = 1;
   texture.dimension = GCM_TEXTURE_DIMS_2D;
   texture.remap = 0xaae4;
   texture.width = texture.height = size;
   texture.depth = 1;
   texture.location = GCM_LOCATION_RSX;
   texture.pitch = size * 4;
   texture.offset = Offset(pixels);
}

// The engine's discs (pgroup.c): the alpha falls like a cosine and is 0 at the edge.
float DiscAlpha(u32 x, u32 y, u32 size)
{
   const float middle = (size - 1) * 0.5f;
   const float distance = hypotf(x - middle, y - middle) / size * (16.0f / 7.5f);
   return distance < 1.0f ? cosf(distance * 1.5707963f) : 0.0f;
}

bool InitMeshes()
{
   constexpr u32 kWhite = 8, kDisc = 32;
   static const f32 kCorners[4][2] = {{-1.0f, 1.0f}, {1.0f, 1.0f}, {1.0f, -1.0f}, {-1.0f, -1.0f}};
   if (s_ready)
      return true;
   u32 *memory = (u32 *)VideoAlloc((kWhite * kWhite + kDisc * kDisc) * sizeof(u32) + sizeof(kCorners));
   if (!memory)
      return false;
   SetTexture(s_whiteTexture, memory, kWhite);
   for (u32 i = 0; i < kWhite * kWhite; ++i)
      *memory++ = 0xffffffff;
   SetTexture(s_discTexture, memory, kDisc);
   for (u32 i = 0; i < kDisc * kDisc; ++i)
      *memory++ = (u32)(DiscAlpha(i % kDisc, i / kDisc, kDisc) * 255.0f + 0.5f) << 24 | 0xffffff;
   s_corners = Offset(memory);
   memcpy(memory, kCorners, sizeof(kCorners));
   SetProgram(s_models, model_vpo, model_fpo, 1 << GCM_VERTEX_ATTRIB_POS | 1 << GCM_VERTEX_ATTRIB_NORMAL |
      1 << GCM_VERTEX_ATTRIB_TEX0 | 1 << GCM_VERTEX_ATTRIB_TEX1);
   s_shapeConst = FindConstant(s_models, "shape[0]");
   s_lightConst = FindConstant(s_models, "light[0]");
   s_partConst = FindConstant(s_models, "part[0]");
   SetProgram(s_sprites, sprite_vpo, sprite_fpo, 1 << GCM_VERTEX_ATTRIB_POS | 1 << GCM_VERTEX_ATTRIB_COLOR0 |
      1 << GCM_VERTEX_ATTRIB_TEX0);
   s_groupConst = FindConstant(s_sprites, "group[0]");
   s_ready = true;
   return true;
}

void BindOwnTexture(gcmTexture &texture)
{
   gcmContextData *context = Context();
   rsxLoadTexture(context, 0, &texture);
   rsxTextureControl(context, 0, GCM_TRUE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
   rsxTextureFilter(context, 0, 0, GCM_TEXTURE_LINEAR, GCM_TEXTURE_LINEAR, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
   rsxTextureWrapMode(context, 0, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, GCM_TEXTURE_CLAMP_TO_EDGE, 0,
      GCM_TEXTURE_ZFUNC_LESS, 0);
}

void BindTexture(const void *texture, bool wrap)
{
   if (texture)
      Ps3RenderBindTexture(0, texture, wrap);
   else
      BindOwnTexture(s_whiteTexture);
}

void LoadView(const sPs3MeshState &state)
{
   const sPs3View &view = state.view;
   int width, height;
   Ps3RenderGetScreen(&width, &height);
   const float scaleX = state.canvas[2] / width, scaleY = state.canvas[3] / height;
   const float centerX = (2.0f * state.canvas[0] + state.canvas[2]) / width - 1.0f;
   const float centerY = 1.0f - (2.0f * state.canvas[1] + state.canvas[3]) / height;
   f32 constants[6][4] = {{0}};
   for (int i = 0; i < 3; ++i)
   {
      constants[0][i] = view.position[i];
      constants[1][i] = view.right[i] * scaleX + view.forward[i] * centerX;
      constants[2][i] = view.up[i] * scaleY + view.forward[i] * centerY;
      constants[3][i] = view.forward[i];
      constants[5][i] = view.fogColor[i];
   }
   constants[4][0] = view.depthScale;
   constants[4][1] = view.depthOffset;
   constants[5][3] = view.fogDistance > 0.0f ? 1.0f / view.fogDistance : 0.0f;
   LoadConstants(s_program->view, constants, 6);
}

void SetArray(u8 attribute, u32 offset, u8 elements)
{
   rsxBindVertexArrayAttrib(Context(), attribute, 0, offset, sizeof(sPs3MeshVertex), elements,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
}

// The depth of the view, or that before its near plane.
void SetDepth(bool near)
{
   const sPs3View &view = s_state.view;
   const f32 depth[1][4] = {{near ? PS3_NEAR_DEPTH_SCALE : view.depthScale,
      near ? PS3_NEAR_DEPTH_OFFSET : view.depthOffset, 0.0f, 0.0f}};
   LoadConstants(s_program->view + 4, depth, 1);
   if (s_state.front)
      Ps3RenderSetDepthLayer(near ? kPs3DepthFrontNear : kPs3DepthFront);
   else
      Ps3RenderSetDepthLayer(near ? kPs3DepthNear : kPs3DepthScene);
}

void SetBlend(bool blend)
{
   if (blend == s_blend)
      return;
   s_blend = blend;
   rsxSetBlendEnable(Context(), blend);
}

void DrawGroups(const sPs3MeshGroup *groups, int count);

// Ghosts and crystals, which one can see through as a whole: only what is in front may
// be blended with the scene, or else the arm behind a ghost's back would be before it.
void DrawDepth(const sPs3MeshGroup *groups, int count)
{
   gcmContextData *context = Context();
   const sPs3MeshState state = s_state;
   rsxSetColorMask(context, 0);
   rsxSetDepthTestEnable(context, GCM_TRUE);
   rsxSetDepthWriteEnable(context, GCM_TRUE);
   s_state.blend = 0;
   DrawGroups(groups, count);
   s_state = state;
   rsxSetColorMask(context, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
   rsxSetDepthTestEnable(context, state.depthTest || state.depthWrite);
   rsxSetDepthWriteEnable(context, state.depthWrite);
}

void DrawGroups(const sPs3MeshGroup *groups, int count)
{
   gcmContextData *context = Context();
   u32 vertices = 0;
   for (int i = 0; i < count; ++i)
   {
      const sPs3MeshGroup &group = groups[i];
      const f32 color[1][4] = {{group.color[0], group.color[1], group.color[2],
         group.alpha > 0.0f ? group.alpha : s_state.alpha}};
      LoadConstants(s_shapeConst + 2, color, 1);
      if (s_texture != group.texture)
      {
         s_texture = group.texture;
         BindTexture(group.texture, s_state.wrap);
      }
      if (s_cutout != group.cutout)
      {
         s_cutout = group.cutout;
         rsxSetAlphaTestEnable(context, s_cutout);
      }
      SetBlend(s_state.blend || s_cutout || group.alpha > 0.0f);
      DrawIndexedTriangles(group.first, group.count);
      vertices += group.count;
   }
   Ps3RenderCountDraws((u32)count, vertices);
}

} // namespace

sPs3Mesh *Ps3MeshCreate(const sPs3MeshVertex *vertices, int vertexCount, const unsigned short *indices,
   int indexCount)
{
   if (!InitMeshes() || vertexCount <= 0 || indexCount <= 0)
      return NULL;
   const u32 vertexBytes = rsxAlign(128, (u32)vertexCount * sizeof(*vertices));
   const u32 indexBytes = (u32)indexCount * sizeof(*indices);
   void *memory = VideoAlloc(vertexBytes + indexBytes);
   if (!memory)
   {
      Ps3Log("[mesh] no video memory for a model of %u KB\n", (vertexBytes + indexBytes) >> 10);
      return NULL;
   }
   memcpy(memory, vertices, (size_t)vertexCount * sizeof(*vertices));
   memcpy((u8 *)memory + vertexBytes, indices, indexBytes);
   sPs3Mesh *mesh = new sPs3Mesh;
   mesh->memory = memory;
   mesh->vertices = Offset(memory);
   mesh->indices = mesh->vertices + vertexBytes;
   return mesh;
}

void Ps3MeshFree(sPs3Mesh *mesh)
{
   if (!mesh)
      return;
   if (s_mesh == mesh)
      s_mesh = NULL;
   VideoFree(mesh->memory);
   delete mesh;
}

static int Begin(const sPs3MeshState *state, const sProgram &program)
{
   const unsigned number = Ps3RenderBeginDirect(&s_number);
   if (!number)
      return 0;
   gcmContextData *context = Context();
   const bool all = number != s_number || s_program != &program;
   if (all)
   {
      s_number = number;
      s_program = &program;
      Bind(program.vertex);
      Bind(program.pixel);
      for (u8 i = 0; i < 16; ++i)
         if (!(program.attributes >> i & 1))
            rsxBindVertexArrayAttrib(context, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
      // The engine sends its state again after this, except for the culling.
      rsxSetFrontFace(context, GCM_FRONTFACE_CCW);
      rsxSetCullFace(context, GCM_CULL_BACK);
      rsxSetColorMask(context, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
      rsxSetBlendEquation(context, GCM_FUNC_ADD, GCM_FUNC_ADD);
      rsxSetBlendFunc(context, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_ONE, GCM_ONE_MINUS_SRC_ALPHA);
      rsxSetAlphaFunc(context, GCM_GEQUAL, 128);
      rsxSetAlphaTestEnable(context, GCM_FALSE);
      rsxSetBlendEnable(context, GCM_FALSE);
      s_blend = false;
      s_mesh = NULL;
      s_texture = &s_number; // none
      s_cutout = 0;
   }
   if (all || memcmp(&state->view, &s_state.view, sizeof(state->view))
      || memcmp(state->canvas, s_state.canvas, sizeof(state->canvas)))
      LoadView(*state);
   if (all || state->depthTest != s_state.depthTest || state->depthWrite != s_state.depthWrite)
   {
      // The RSX writes depth only with the test switched on.
      rsxSetDepthTestEnable(context, state->depthTest || state->depthWrite);
      rsxSetDepthFunc(context, state->depthTest ? GCM_LEQUAL : GCM_ALWAYS);
      rsxSetDepthWriteEnable(context, state->depthWrite);
   }
   if (all || memcmp(state->clip, s_state.clip, sizeof(state->clip)))
      Ps3RenderSetScissor(state->clip[0], state->clip[1], state->clip[2], state->clip[3]);
   if (state->wrap != s_state.wrap)
      s_texture = &s_number;
   s_state = *state;
   return 1;
}

int Ps3MeshBegin(const sPs3MeshState *state)
{
   return InitMeshes() ? Begin(state, s_models) : 0;
}

void Ps3MeshDraw(const sPs3Mesh *mesh, const tPs3MeshPart *parts, int partCount, const float *scale,
   const sPs3MeshLight *light, const sPs3MeshGroup *groups, int count, int near)
{
   gcmContextData *context = Context();
   rsxSetCullFaceEnable(context, GCM_TRUE);
   if (s_mesh != mesh)
   {
      s_mesh = mesh;
      SetArray(GCM_VERTEX_ATTRIB_POS, mesh->vertices + offsetof(sPs3MeshVertex, position), 4);
      SetArray(GCM_VERTEX_ATTRIB_NORMAL, mesh->vertices + offsetof(sPs3MeshVertex, normal), 4);
      SetArray(GCM_VERTEX_ATTRIB_TEX0, mesh->vertices + offsetof(sPs3MeshVertex, uv), 3);
      SetArray(GCM_VERTEX_ATTRIB_TEX1, mesh->vertices + offsetof(sPs3MeshVertex, place), 3);
      BindIndices(mesh->indices);
   }
   LoadConstants(s_partConst, parts[0], (u32)partCount * 4);
   LoadConstants(s_lightConst, (const f32 (*)[4])light, sizeof(*light) / 16);
   f32 shape[2][4] = {{1.0f, 1.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 1.0f, 0.0f}};
   if (scale)
   {
      memcpy(shape[0], scale, 3 * sizeof(*scale));
      shape[1][0] = scale[1] * scale[2];
      shape[1][1] = scale[2] * scale[0];
      shape[1][2] = scale[0] * scale[1];
      shape[1][3] = 1.0f;
   }
   LoadConstants(s_shapeConst, shape, 2);
   const bool hollow = s_state.blend && s_state.alpha < 1.0f && s_state.depthTest;
   if (near)
   {
      SetDepth(true);
      if (hollow)
         DrawDepth(groups, count);
      DrawGroups(groups, count);
   }
   if (near || s_state.front)
      SetDepth(false);
   if (hollow)
      DrawDepth(groups, count);
   DrawGroups(groups, count);
   if (s_state.front)
      Ps3RenderSetDepthLayer(kPs3DepthScene);
   rsxSetCullFaceEnable(context, GCM_FALSE);
}

sPs3Sprite *Ps3MeshAllocSprites(int count)
{
   return (sPs3Sprite *)FrameAlloc((u32)count * sizeof(sPs3Sprite), sizeof(sPs3Sprite), &s_spriteOffset);
}

int Ps3MeshDrawSprites(const sPs3MeshState *state, const sPs3SpriteGroup *group, int count)
{
   if (!InitMeshes() || !Begin(state, s_sprites))
      return 0;
   gcmContextData *context = Context();
   int width, height;
   Ps3RenderGetScreen(&width, &height);
   const float x = 2.0f / width, y = 2.0f / height;
   // For discs the engine has 16 steps of alpha and cuts off what is between them.
   const f32 constants[2][4] = {{group->size * x, group->size * y, group->smallest * x, group->smallest * y},
      {group->square ? 0.0f : group->alpha, group->square ? -state->alpha : 1.0f / 30.0f, 0.0f, 0.0f}};
   LoadConstants(s_groupConst, group->rows, 3);
   LoadConstants(s_groupConst + 3, constants, 2);
   if (s_texture != &s_discTexture)
   {
      s_texture = &s_discTexture;
      BindOwnTexture(s_discTexture);
   }
   SetBlend(true);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_POS, 4, s_spriteOffset, sizeof(sPs3Sprite), 3,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_COLOR0, 4, s_spriteOffset + offsetof(sPs3Sprite, color),
      sizeof(sPs3Sprite), 4, GCM_VERTEX_DATA_TYPE_U8, GCM_LOCATION_CELL);
   rsxBindVertexArrayAttrib(context, GCM_VERTEX_ATTRIB_TEX0, 4, s_corners, 2 * sizeof(f32), 2,
      GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
   rsxSetFrequencyDividerOperation(context, GCM_FREQUENCY_MODULO << GCM_VERTEX_ATTRIB_TEX0);
   u32 ranges[32], n = 0;
   for (u32 first = 0, left = (u32)count * 4; left;)
   {
      const u32 part = left < 256 ? left : 256;
      ranges[n++] = (part - 1) << 24 | first;
      first += part;
      left -= part;
      if (n == 32 || !left)
      {
         DrawRanges(GCM_TYPE_QUADS, ranges, n);
         n = 0;
      }
   }
   rsxSetFrequencyDividerOperation(context, 0);
   Ps3RenderCountDraws(1, (u32)count * 4);
   return 1;
}
