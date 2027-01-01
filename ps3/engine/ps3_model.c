// Models and creatures as fixed triangles in video memory. They are prepared when a
// level has been loaded (objmodelPrepareAll), or when they are drawn for the first
// time. After that a frame only needs the matrices of their parts, their lights,
// colors and textures; the vertex program does the rest.
//
// Order: the triangles of a model are grouped by what they are covered with. This is
// not the order of the engine, which goes through a tree from back to front. It makes
// no difference with a depth test, except for what one can see through.
#include <ps3_model.h>
#include <ps3_mesh.h>
#include <ps3_world.h>
#include <ps3_base.h>
#include <ps3_profile.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include <lg.h>
#include <dev2d.h>
#include <r3d.h>
#include <lgd3d.h>
#include <matrix.h>
#include <md.h>
#include <mm.h>
#include <mm_.h>
#include <qt.h>

#include <mlight.h>
#include <objmodel.h>

enum { kTexture, kColor, kPaletteColor, kMaterial }; // what sGroup::number means

#define MAX_GROUPS 64
#define LONGEST_LIMB 6.0f // of a creature, in feet

typedef struct
{
   int kind, number;
   float alpha; // 0: not transparent
   int first, count; // indices
} sGroup;

typedef struct
{
   const void *source;
   sPs3Mesh *mesh; // NULL: the engine has to draw this model
   int groupCount;
   sGroup groups[];
} sModel;

extern BOOL g_lgd3d;
extern mmf_attachment_cback mmd_attachment_cback; // libsrc/mm/render.c

static sModel *s_models[MAX_OBJMODELS];
static BOOL s_off;
static sPs3ModelRecord *s_record;

// ---- Preparing a model -------------------------------------------------------------

typedef struct
{
   ushort group;
   ushort corner[3];
} sTriangle;

static struct
{
   sPs3MeshVertex *vertices;
   int *next; // vertex with the same hash
   int first[1024];
   int vertexCount;
   sTriangle *triangles;
   int triangleCount;
   sGroup groups[MAX_GROUPS];
   int groupCount;
   const char *failed; // why the engine has to draw this model
} B;

static void BeginModel(int vertices, int triangles)
{
   memset(&B, 0, sizeof(B));
   memset(B.first, -1, sizeof(B.first));
   B.vertices = Malloc(vertices * sizeof(*B.vertices) + 1);
   B.next = Malloc(vertices * sizeof(*B.next) + 1);
   B.triangles = Malloc(triangles * sizeof(*B.triangles) + 1);
   if (!B.vertices || !B.next || !B.triangles)
      B.failed = "no memory";
}

static sModel *EndModel(const void *source)
{
   sModel *model = NULL;
   ushort *indices = NULL;
   int i, j, count = 0;
   if (!B.failed && B.vertexCount <= 65535)
      indices = Malloc(B.triangleCount * 3 * sizeof(*indices) + 1);
   model = Malloc(sizeof(*model) + B.groupCount * sizeof(*model->groups));
   if (model)
   {
      model->source = source;
      model->mesh = NULL;
      model->groupCount = 0;
   }
   if (model && indices)
   {
      // What one can see through comes last.
      for (i = 0; i < 2 * B.groupCount; ++i)
      {
         const int number = i % B.groupCount;
         sGroup *group = &model->groups[model->groupCount];
         if ((B.groups[number].alpha > 0.0f) != (i >= B.groupCount))
            continue;
         *group = B.groups[number];
         group->first = count;
         for (j = 0; j < B.triangleCount; ++j)
            if (B.triangles[j].group == number)
            {
               memcpy(indices + count, B.triangles[j].corner, sizeof(B.triangles[j].corner));
               count += 3;
            }
         group->count = count - group->first;
         ++model->groupCount;
      }
      model->mesh = Ps3MeshCreate(B.vertices, B.vertexCount, indices, count);
   }
   if (B.failed)
      Ps3Log("[models] drawn by the engine: %s\n", B.failed);
   Free(indices);
   Free(B.vertices);
   Free(B.next);
   Free(B.triangles);
   return model;
}

static int FindGroup(int kind, int number, float alpha)
{
   int i;
   for (i = 0; i < B.groupCount; ++i)
      if (B.groups[i].kind == kind && B.groups[i].number == number && B.groups[i].alpha == alpha)
         return i;
   if (i == MAX_GROUPS)
   {
      B.failed = "too many materials";
      return 0;
   }
   B.groups[i].kind = kind;
   B.groups[i].number = number;
   B.groups[i].alpha = alpha;
   return B.groupCount++;
}

static int AddVertex(const sPs3MeshVertex *vertex)
{
   const uint *words = (const uint *)vertex;
   uint hash = 0;
   int i;
   for (i = 0; i < (int)(sizeof(*vertex) / sizeof(*words)); ++i)
      hash = (hash ^ words[i]) * 0x9e3779b1u;
   hash >>= 22;
   for (i = B.first[hash]; i >= 0; i = B.next[i])
      if (!memcmp(&B.vertices[i], vertex, sizeof(*vertex)))
         return i;
   i = B.vertexCount++;
   B.vertices[i] = *vertex;
   B.next[i] = B.first[hash];
   B.first[hash] = i;
   return i;
}

static void AddTriangle(int group, int a, int b, int c)
{
   sTriangle *triangle = &B.triangles[B.triangleCount];
   if (a == b || b == c || a == c)
      return;
   triangle->group = group;
   triangle->corner[0] = a;
   triangle->corner[1] = b;
   triangle->corner[2] = c;
   ++B.triangleCount;
}

// Seen from the side to which the normal points, the corners of a triangle have to
// turn to the left.
static BOOL IsTurned(const mxs_vector *const *corners, int count, const mxs_vector *normal)
{
   mxs_vector sum, a, b, product;
   int i;
   mx_zero_vec(&sum);
   for (i = 1; i + 1 < count; ++i)
   {
      mx_sub_vec(&a, corners[i], corners[0]);
      mx_sub_vec(&b, corners[i + 1], corners[0]);
      mx_cross_vec(&product, &a, &b);
      mx_addeq_vec(&sum, &product);
   }
   return mx_dot_vec(&sum, normal) < 0.0f;
}

static void SetNormal(sPs3MeshVertex *vertex, ulong normal)
{
   vertex->normal[0] = X_NORM(normal);
   vertex->normal[1] = Y_NORM(normal);
   vertex->normal[2] = Z_NORM(normal);
}

typedef void (*fVisitPolygon)(const mds_model *model, const mds_pgon *polygon);
static int s_corners;

static void CountPolygon(const mds_model *model, const mds_pgon *polygon)
{
   s_corners += polygon->num;
}

static void AddPolygon(const mds_model *model, const mds_pgon *polygon)
{
   const mxs_vector *points = md_point_list(model), *corners[256];
   const mds_light *lights = md_light_list(model);
   const mds_uv *uvs = (const mds_uv *)((const uchar *)model + model->uv_off);
   const mds_subobj *parts = md_subobj_list(model);
   const int n = polygon->num;
   int vertices[256];
   int i, part, group, kind;
   float alpha = 0.0f;
   BOOL turned;
   switch (polygon->type & MD_PGON_PRIM_MASK)
   {
      case MD_PGON_PRIM_NONE: return;
      case MD_PGON_PRIM_SOLID:
         kind = (polygon->type & MD_PGON_COLOR_MASK) == MD_PGON_COLOR_VCOL ? kColor : kPaletteColor;
         break;
      case MD_PGON_PRIM_TMAP: kind = kTexture; break;
      default: B.failed = "lines"; return;
   }
   if (n < 3)
      return;
   if (md_has_alpha(model))
   {
      const mds_pgon_aux *extra = (const mds_pgon_aux *)&polygon->verts[(kind == kTexture ? 3 : 2) * n];
      if (extra->mat < model->mats)
         alpha = md_amat(model, extra->mat)->trans;
   }
   group = FindGroup(kind, polygon->data, alpha);
   for (i = 0; i < n; ++i)
   {
      sPs3MeshVertex vertex;
      const int point = polygon->verts[i];
      memset(&vertex, 0, sizeof(vertex));
      for (part = 0; part < model->subobjs; ++part)
         if (point >= parts[part].point_start && point < parts[part].point_start + parts[part].point_num)
            break;
      if (part == model->subobjs)
      {
         B.failed = "a point of no part";
         return;
      }
      corners[i] = &points[point];
      memcpy(vertex.position, &points[point], sizeof(vertex.position));
      vertex.part = 4.0f * part;
      if (polygon->type & MD_PGON_LIGHT_ON)
      {
         const mds_light *light = &lights[polygon->verts[n + i]];
         SetNormal(&vertex, light->norm);
         memcpy(vertex.place, &points[light->point], sizeof(vertex.place));
         if (md_has_illum(model) && light->mat < model->mats && md_amat(model, light->mat)->illum > 0.0f)
            vertex.glow = md_amat(model, light->mat)->illum;
      }
      else
         vertex.glow = -1.0f;
      if (kind == kTexture)
      {
         vertex.uv[0] = uvs[polygon->verts[2 * n + i]].u;
         vertex.uv[1] = uvs[polygon->verts[2 * n + i]].v;
      }
      vertices[i] = AddVertex(&vertex);
   }
   turned = IsTurned(corners, n, &md_norm_list(model)[polygon->norm]);
   for (i = 1; i + 1 < n; ++i)
      if (turned)
         AddTriangle(group, vertices[0], vertices[i + 1], vertices[i]);
      else
         AddTriangle(group, vertices[0], vertices[i], vertices[i + 1]);
}

static void VisitPolygons(const mds_model *model, const ushort *list, int count, fVisitPolygon visit)
{
   while (--count >= 0)
      visit(model, (const mds_pgon *)((const uchar *)model + model->pgon_off + *list++));
}

static void VisitNodes(const mds_model *model, const uchar *node, fVisitPolygon visit)
{
   const uchar *nodes = (const uchar *)model + model->node_off;
   switch (*node)
   {
      case MD_NODE_RAW:
      {
         const mds_node_raw *raw = (const mds_node_raw *)node;
         VisitPolygons(model, raw->polys, raw->num, visit);
         break;
      }
      case MD_NODE_SPLIT:
      {
         const mds_node_split *split = (const mds_node_split *)node;
         VisitPolygons(model, split->polys, split->pgons_before, visit);
         VisitNodes(model, nodes + split->node_behind, visit);
         VisitNodes(model, nodes + split->node_front, visit);
         VisitPolygons(model, split->polys + split->pgons_before, split->pgons_after, visit);
         break;
      }
      case MD_NODE_CALL:
      {
         const mds_node_call *call = (const mds_node_call *)node;
         VisitPolygons(model, call->polys, call->pgons_before, visit);
         VisitNodes(model, nodes + call->node_call, visit);
         VisitPolygons(model, call->polys + call->pgons_before, call->pgons_after, visit);
         break;
      }
      case MD_NODE_SUBOBJ: VisitNodes(model, node + sizeof(mds_node_subobj), visit); break;
      case MD_NODE_VCALL: B.failed = "something the engine adds"; break;
   }
}

static sModel *PrepareModel(const mds_model *model)
{
   const uchar *nodes = (const uchar *)model + model->node_off;
   s_corners = 0;
   VisitNodes(model, nodes, CountPolygon);
   BeginModel(s_corners, s_corners);
   if (model->subobjs > PS3_MESH_PARTS)
      B.failed = "too many parts";
   if (!B.failed)
      VisitNodes(model, nodes, AddPolygon);
   return EndModel(model);
}

static sModel *PrepareMesh(const mms_model *model)
{
   const mms_segment *segment = mm_segment_list(model);
   const mms_smatseg *chunks = mm_smatseg_list(model);
   const mms_mapping *mappings = mm_mapping_list(model);
   const mms_pgon *polygons = mm_pgon_list(model);
   const mxs_vector *points = mm_vert_vec_list(model);
   const mms_uvn *uvns = mm_vert_uvn_list(model);
   const mms_weight *weights = mm_weight_list(model);
   int i, j, k;
   BeginModel(model->verts, model->pgons);
   if (model->segs > PS3_MESH_PARTS)
      B.failed = "too many parts";
   if (B.failed)
      return EndModel(model);
   memset(B.vertices, 0, model->verts * sizeof(*B.vertices));
   B.vertexCount = model->verts;
   for (i = 0; i < model->segs; ++i, ++segment)
      for (j = 0; j < segment->smatsegs; ++j)
      {
         const mms_data_chunk *chunk = &chunks[mappings[segment->map_start + j]].data;
         for (k = 0; k < chunk->verts; ++k)
         {
            const int number = chunk->vert_start + k;
            sPs3MeshVertex *vertex = &B.vertices[number];
            memcpy(vertex->position, &points[number], sizeof(vertex->position));
            memcpy(vertex->place, &points[number], sizeof(vertex->place));
            vertex->part = 4.0f * i;
            SetNormal(vertex, uvns[number].norm);
            if (segment->flags & MMSEG_FLAG_STRETCHY)
               vertex->turn = weights[chunk->weight_start + k];
            vertex->uv[0] = uvns[number].u;
            vertex->uv[1] = uvns[number].v;
         }
      }
   // Always with their corners to the left.
   for (i = 0; i < model->pgons; ++i, ++polygons)
      AddTriangle(FindGroup(kMaterial, polygons->smatr_id, 0.0f), polygons->v[0], polygons->v[1], polygons->v[2]);
   return EndModel(model);
}

void Ps3ModelForget(int index)
{
   sModel *model = s_models[index];
   if (!model)
      return;
   Ps3MeshFree(model->mesh);
   Free(model);
   s_models[index] = NULL;
}

// ---- Drawing -----------------------------------------------------------------------

void Ps3ModelSetRows(float rows[3][4], const mxs_trans *trans)
{
   int i;
   for (i = 0; i < 3; ++i)
   {
      rows[i][0] = trans->mat.vec[0].el[i];
      rows[i][1] = trans->mat.vec[1].el[i];
      rows[i][2] = trans->mat.vec[2].el[i];
      rows[i][3] = trans->vec.el[i];
   }
}

static void SetRows(tPs3MeshPart part, const mxs_trans *trans)
{
   Ps3ModelSetRows(part, trans);
   part[3][0] = 1.0f;
   part[3][1] = part[3][2] = part[3][3] = 0.0f;
}

// The engine turns vectors by the inverse of what is usual for these numbers.
static void SetTurn(tPs3MeshPart part, const quat *turn)
{
   const float sign = turn->w < 0.0f ? 1.0f : -1.0f; // the shorter way
   const float length = sqrtf(turn->x * turn->x + turn->y * turn->y + turn->z * turn->z);
   if (length < 0.0001f)
      return;
   part[3][0] = turn->x * sign / length;
   part[3][1] = turn->y * sign / length;
   part[3][2] = turn->z * sign / length;
   part[3][3] = 2.0f * atan2f(length, fabsf(turn->w));
}

static void SetLight(sPs3MeshLight *light, BOOL lit)
{
   mls_light_setup setup;
   int i, j;
   memset(light, 0, sizeof(*light));
   light->ambient[0] = light->ambient[1] = light->ambient[2] = 1.0f;
   light->glow = mld_illum_scale;
   for (i = 0; i < 4; ++i)
      light->near[0][i] = 1e6f;
   if (!lit)
      return;
   ml_multi_get_lights(&setup);
   light->ambient[0] = setup.ambient.x;
   light->ambient[1] = setup.ambient.y;
   light->ambient[2] = setup.ambient.z;
   for (i = 0; i < setup.num_near && i < 4; ++i)
      for (j = 0; j < 3; ++j)
      {
         light->near[j][i] = setup.near_lights[i].loc.el[j];
         light->near[j + 3][i] = setup.near_lights[i].bright.el[j];
      }
   for (i = 0; i < setup.num_far && i < 8; ++i)
      for (j = 0; j < 3; ++j)
      {
         light->far[i >> 2][j][i & 3] = setup.far_lights[-i].loc.el[j];
         light->far[i >> 2][j + 3][i & 3] = setup.far_lights[-i].bright.el[j];
      }
}

static void SetState(sPs3MeshState *state, const sLgd3dState *engine)
{
   int i;
   Ps3WorldGetView(&state->view);
   state->view.depthScale = (float)engine->z_scale;
   state->view.depthOffset = (float)engine->z_offset;
   state->view.fogDistance = engine->fog_distance;
   for (i = 0; i < 3; ++i)
      state->view.fogColor[i] = engine->fog_color[i];
   state->canvas[0] = engine->x_offset;
   state->canvas[1] = engine->y_offset;
   state->canvas[2] = grd_bm.w;
   state->canvas[3] = grd_bm.h;
   state->clip[0] = engine->x_offset + fix_float(grd_gc.clip.f.left);
   state->clip[1] = engine->y_offset + fix_float(grd_gc.clip.f.top);
   state->clip[2] = engine->x_offset + fix_float(grd_gc.clip.f.right);
   state->clip[3] = engine->y_offset + fix_float(grd_gc.clip.f.bot);
   state->alpha = engine->blend ? engine->alpha : 1.0f;
   state->blend = engine->blend;
   // Without a test the engine draws things in the right order: the weapon and, after
   // a flash, the HUD. Here they need the test, but not against the scene.
   state->front = !engine->zcompare && engine->zwrite;
   state->depthTest = engine->zcompare || state->front;
   state->depthWrite = engine->zwrite;
   state->wrap = engine->wrap;
}

void Ps3ModelGetColor(int number, float color[3])
{
   const int old = grd_gc.fcolor;
   uint rgb;
   r3_set_color(number);
   rgb = lgd3d_solid_color();
   grd_gc.fcolor = old;
   color[0] = (rgb >> 16 & 255) / 255.0f;
   color[1] = (rgb >> 8 & 255) / 255.0f;
   color[2] = (rgb & 255) / 255.0f;
}

static void SetTexture(sPs3MeshGroup *group, r3s_texture texture)
{
   group->texture = texture ? lgd3d_use_texture(texture) : NULL;
   group->color[0] = group->color[1] = group->color[2] = 1.0f;
   group->cutout = texture && texture->flags & BMF_TRANS;
}

static void SetMaterial(sPs3MeshGroup *group, const mms_model *model, int number)
{
   ulong handle;
   int type;
   if (model->version == MM_ACCLD_VER)
   {
      const mms_ssmatr *material = (const mms_ssmatr *)mm_smatr_list(model) + number;
      handle = material->handle;
      type = material->type;
   }
   else
   {
      const mms_smatr *material = mm_smatr_list(model) + number;
      handle = material->handle;
      type = material->type;
   }
   if (type == MM_MAT_TMAP)
      SetTexture(group, mm_resolve_texture(handle));
   else
      Ps3ModelGetColor((number + 50) % 255 + 1, group->color);
}

static BOOL IsVisible(const mxs_trans *trans, float radius)
{
   const mxs_trans *eye = r3_get_view_trans();
   const float across = r3_get_zoom(), up = across * grd_bm.w / (grd_bm.h * r3_get_aspect());
   mxs_vector v;
   float depth;
   mx_sub_vec(&v, &trans->vec, &eye->vec);
   depth = mx_dot_vec(&v, &eye->mat.vec[0]) + radius;
   return depth > 0.0f && fabsf(mx_dot_vec(&v, &eye->mat.vec[1])) * across < depth + radius * across
      && fabsf(mx_dot_vec(&v, &eye->mat.vec[2])) * up < depth + radius * up;
}

// Something of a thing of this size may be in front of the near plane.
static BOOL IsNear(const mxs_vector *place, float radius)
{
   radius += PS3_NEAR_REACH;
   return mx_dist2_vec(place, &r3_get_view_trans()->vec) < radius * radius;
}

static void SetGroups(sPs3MeshGroup *groups, const sModel *model, const mms_model *mesh)
{
   int i;
   PS3_ZONE("Textures and colors");
   memset(groups, 0, model->groupCount * sizeof(*groups));
   for (i = 0; i < model->groupCount; ++i)
   {
      const sGroup *group = &model->groups[i];
      groups[i].first = group->first;
      groups[i].count = group->count;
      groups[i].alpha = group->alpha;
      switch (group->kind)
      {
         case kTexture: SetTexture(&groups[i], mdd_vtext_tab[group->number]); break;
         case kColor: Ps3ModelGetColor(mdd_vcolor_tab[group->number], groups[i].color); break;
         case kPaletteColor: Ps3ModelGetColor(group->number, groups[i].color); break;
         case kMaterial: SetMaterial(&groups[i], mesh, group->number); break;
      }
   }
   PS3_ZONE_END();
}

static void Draw(const sModel *model, const mms_model *mesh, const tPs3MeshPart *parts, int partCount,
   const mxs_vector *scale, BOOL lit, BOOL near, const sLgd3dState *engine)
{
   sPs3MeshGroup groups[MAX_GROUPS];
   sPs3MeshLight light;
   sPs3MeshState state;
   int i;
   SetGroups(groups, model, mesh);
   PS3_ZONE("Mesh state");
   SetState(&state, engine);
   i = Ps3MeshBegin(&state);
   PS3_ZONE_END();
   if (!i)
      return;
   PS3_ZONE("Mesh lights");
   SetLight(&light, lit);
   PS3_ZONE_END();
   PS3_ZONE("Mesh commands");
   Ps3MeshDraw(model->mesh, parts, partCount, scale ? scale->el : NULL, &light, groups, model->groupCount, near);
   PS3_ZONE_END();
   if (s_record && !scale && !mesh && partCount <= (int)(sizeof(s_record->parts) / sizeof(s_record->parts[0])))
   {
      s_record->source = model->source;
      s_record->partCount = partCount;
      s_record->near = near;
      s_record->state = state;
      s_record->light = light;
      memcpy(s_record->parts, parts, partCount * sizeof(*parts));
   }
}

void Ps3ModelWriteDown(sPs3ModelRecord *record)
{
   s_record = record;
   if (record)
      record->source = NULL;
}

// The matrices of a part and of all that hangs on it.
static void SetParts(tPs3MeshPart *parts, const mds_subobj *list, int number, const mxs_trans *parent,
   const mds_parm *parms, const mxs_vector *scale)
{
   for (; number != -1; number = list[number].next)
   {
      const mds_subobj *part = &list[number];
      mxs_trans own = part->trans, trans;
      if (part->type == MD_SUB_NONE)
         trans = *parent;
      else
      {
         mx_elmuleq_vec(&own.vec, scale);
         mx_mul_trans(&trans, parent, &own);
         if (part->type == MD_SUB_ROT)
         {
            const mxs_matrix old = trans.mat;
            mx_rot_x_mat(&trans.mat, &old, parms[part->parm].ang);
         }
         else
            mx_scale_add_vec(&trans.vec, &trans.vec, &trans.mat.vec[0], parms[part->parm].slide);
      }
      SetRows(parts[number], &trans);
      if (part->child != -1)
         SetParts(parts, list, part->child, &trans, parms, scale);
   }
}

static sModel *FindModel(int index, const void *source)
{
   sModel *model = s_models[index];
   if (model && model->source != source)
   {
      Ps3ModelForget(index);
      model = NULL;
   }
   return model;
}

void Ps3ModelPrepare(int index, mds_model *model)
{
   if (!FindModel(index, model))
      s_models[index] = PrepareModel(model);
}

void Ps3ModelPrepareMesh(int index, mms_model *model)
{
   if (!FindModel(index, model))
      s_models[index] = PrepareMesh(model);
}

static BOOL CanDraw(sLgd3dState *state)
{
   if (s_off || !g_lgd3d)
      return FALSE;
   lgd3d_get_state(state);
   return state->usual;
}

BOOL Ps3ModelGetState(sPs3MeshState *state)
{
   sLgd3dState engine;
   if (!CanDraw(&engine))
      return FALSE;
   SetState(state, &engine);
   return TRUE;
}

BOOL Ps3ModelDraw(int index, mds_model *source, const mds_parm *parms, const mxs_vector *scale, BOOL lit)
{
   tPs3MeshPart parts[PS3_MESH_PARTS];
   const mxs_trans *trans;
   sLgd3dState engine;
   sModel *model;
   const BOOL scaled = scale->x != 1.0f || scale->y != 1.0f || scale->z != 1.0f;
   float size;
   if (!CanDraw(&engine))
      return FALSE;
   model = FindModel(index, source);
   if (!model)
      model = s_models[index] = PrepareModel(source);
   if (!model || !model->mesh)
      return FALSE;
   trans = r3_get_object_trans();
   if (s_record)
      s_record->index = index;
   size = fabsf(scale->x);
   size = size > fabsf(scale->y) ? size : fabsf(scale->y);
   size = size > fabsf(scale->z) ? size : fabsf(scale->z);
   if (!IsVisible(trans, source->radius * size))
      return TRUE;
   PS3_ZONE("Parts");
   SetParts(parts, md_subobj_list(source), 0, trans, parms, scale);
   PS3_ZONE_END();
   Draw(model, NULL, parts, source->subobjs, scaled ? scale : NULL, lit, IsNear(&trans->vec, source->radius * size),
      &engine);
   return TRUE;
}

BOOL Ps3ModelRepeat(const sPs3ModelRecord *record)
{
   sPs3MeshGroup groups[MAX_GROUPS];
   const sModel *model;
   if (s_off || !g_lgd3d || !record->source)
      return FALSE;
   model = FindModel(record->index, record->source);
   if (!model || !model->mesh)
      return FALSE;
   SetGroups(groups, model, NULL);
   if (Ps3MeshBegin(&record->state))
      Ps3MeshDraw(model->mesh, record->parts, record->partCount, NULL, &record->light, groups, model->groupCount,
         record->near);
   return TRUE;
}

BOOL Ps3ModelDrawMesh(int index, mms_model *source, mms_custom_data *custom)
{
   const mms_segment *segment = mm_segment_list(source);
   const int attachments = custom ? custom->num_attachments : 0;
   tPs3MeshPart parts[PS3_MESH_PARTS];
   mxs_trans held[16];
   sLgd3dState engine;
   sModel *model;
   BOOL near = FALSE;
   int i, j;
   if (!CanDraw(&engine) || attachments > 16)
      return FALSE;
   model = FindModel(index, source);
   if (!model)
      model = s_models[index] = PrepareMesh(source);
   if (!model || !model->mesh)
      return FALSE;
   PS3_ZONE("Joints");
   for (i = 0; i < source->segs; ++i, ++segment)
   {
      mxs_trans trans;
      if (!segment->smatsegs && !attachments)
         continue;
      if (segment->flags & MMSEG_FLAG_STRETCHY)
      {
         quat turn;
         stretchy_joint_cback(source, segment->joint_id, &trans, &turn);
         SetRows(parts[i], &trans);
         SetTurn(parts[i], &turn);
      }
      else
      {
         joint_pos_cback(source, segment->joint_id, &trans);
         SetRows(parts[i], &trans);
      }
      near = near || IsNear(&trans.vec, LONGEST_LIMB);
      for (j = 0; j < attachments; ++j)
         if (custom->attachment_list[j].segment_index == i)
            mx_mul_trans(&held[j], &trans, &custom->attachment_list[j].relative_trans);
   }
   PS3_ZONE_END();
   Draw(model, source, parts, source->segs, NULL, TRUE, near, &engine);
   for (i = attachments - 1; i >= 0; --i)
      mmd_attachment_cback(&held[i], &custom->attachment_list[i]);
   return TRUE;
}

BOOL Ps3ModelCommand(const char *name, const char *arguments)
{
   if (strcmp(name, "models"))
      return FALSE;
   if (*arguments)
      s_off = !atoi(arguments);
   Ps3Log("[models] drawn by %s\n", s_off ? "the engine" : "the RSX");
   return TRUE;
}
