// The engine's side of the world renderer. When a level is drawn for the first
// time, its polygons become fixed triangles in video memory and its lightmaps
// parts of one picture. A frame only names the triangles of the visible cells and
// rewrites the lightmaps of flickering and moving lights. ps3_scene.cpp draws.
//
// The engine draws the cells from back to front without a depth test and has to
// touch each polygon; here the nearest cells come first and the RSX drops what
// faces away or is hidden.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <g2pt.h>
#include <r3d.h>
#include <lgd3d.h>
#include <matrix.h>
#include <tmgr.h>

#include <portal_.h>
#include <portsky.h>
#include <port.h>
#include <objmodel.h>
#include <texmem.h>
#include <wrdb.h>
#include <wrdbrend.h>
#include <wrfunc.h>

#include <ps3_base.h>

#include "ps3_scene.h"
#include "ps3_world.h"

extern int portal_sky_id;      // ptdrawhw.c
extern BOOL bRenderNewSky;     // portal.c
extern mxs_vector portal_camera_loc;
extern float hw_water_tex_scale;
extern uchar *portal_anim_light_intensity;
extern void (*portal_queue_water_poly)(void);
extern bool portal_is_star_sky_texture(ushort texture_id);
extern void portal_set_water_palette(r3s_texture texture);
extern void portal_visit_dynamic_lm(void (*visit)(PortalLightMap *lm));
extern void SetZNearFar(double z_near, double z_far); // render.cpp

// The engine's defaults are 1 and 200, but the world is larger than 200. What is nearer
// than the near plane gets a layer of its own, see ps3_scene.h. Other ways do not work:
// - With the depth clamp the RSX drops triangles that reach behind the eye, whatever
//   rsxSetZMinMaxControl() says (the emulator does too).
// - A near plane that moves towards the eye costs precision: at 0.002 the RSX cannot
//   tell surfaces apart that are 1 % of their distance behind each other.
// - Depth as floating point numbers, also in reverse: even less precise on the RSX, and
//   without its early rejection ("depth" in ps3_hwtest measures this).
#define NEAR_PLANE ((double)PS3_NEAR_PLANE)
#define FAR_PLANE 4096.0

#define MAX_LIGHT_TEXELS 4096 // 64x64
#define MAX_RUN 256           // vertices in one draw command

enum { kWall, kSky, kWater, kBlack, kKinds };

// Triangles that are drawn with the same state.
typedef struct
{
   uint key; // all of the following
   ushort texture;
   uchar kind;
   uchar motion; // index into portal_cell_motion, 0: the texture does not move
   uchar axis;   // from which a moving texture is projected
} sGroup;

// Consecutive triangles of a cell that belong to one group.
typedef struct
{
   uint range; // (vertices - 1) << 24 | first vertex
   ushort group;
   uchar plane; // of water
} sRun;

typedef struct
{
   uint run;             // its first one; they are sorted by kind
   ushort runs[kKinds];
   uint polygon;         // the first one of its rendered polygons
} sCell;

typedef struct
{
   uint range;
   ushort x, y; // of its lightmap, 0: none
   int cell;
} sPolygon;

typedef enum { kNothing, kReady, kFailed } eState;

static BOOL s_enabled = TRUE;
static eState s_state;
static BOOL s_texturesChanged;
static int s_skyId; // for which the runs were made

static sCell *s_cells;
static sPolygon *s_polygons;
static sRun *s_runs;
static sGroup *s_groups;
static int s_groupCount, s_groupLimit;

// For one frame.
static struct { uint range; ushort batch; } *s_visible;
static uint *s_ranges;
static short *s_batchOf; // of a group, without and with fog
static sPs3WorldBatch *s_batches;
static ushort *s_batchKey;
static float (*s_flows)[2][4];

// The lightmaps that contain the light of moving lamps.
#define MAX_DYNAMIC 2048
static uint s_dynamic[MAX_DYNAMIC];
static int s_dynamicCount;

#define MAX_WATER 1024
static struct { uint range; ushort group; uchar fog, near; } s_water[MAX_WATER];
static int s_waterCount, s_waterNext;

static uint s_skyPalette; // for which the cube was made

// ---- Polygons ---------------------------------------------------------------------

static int WaterAxis(const PortalCellMotion *motion, const mxs_vector *normal)
{
   int axis = motion->major_axis;
   // As in portal_position_portal_texture().
   if (axis > MEDIUM_AXIS_Z || normal->el[axis] == 0.0f)
   {
      axis = MEDIUM_AXIS_X;
      if (fabsf(normal->y) > fabsf(normal->el[axis]))
         axis = MEDIUM_AXIS_Y;
      if (fabsf(normal->z) > fabsf(normal->el[axis]))
         axis = MEDIUM_AXIS_Z;
   }
   return axis;
}

static BOOL IsSky(ushort texture)
{
   return portal_is_star_sky_texture(texture) || portal_get_texture(texture) == NULL;
}

static BOOL IsLit(const PortalCell *r, int i)
{
   return r->light_list && r->light_list[i].data && r->light_list[i].w && r->light_list[i].h &&
      !(r->poly_list[i].flags & RENDER_DOESNT_LIGHT);
}

static int FindGroup(sGroup *group)
{
   int i;
   group->key = (uint)group->kind << 26 | (uint)group->axis << 24 | (uint)group->motion << 16 | group->texture;
   for (i = s_groupCount - 1; i >= 0; --i)
      if (s_groups[i].key == group->key)
         return i;
   if (s_groupCount == s_groupLimit)
   {
      const int limit = s_groupLimit ? s_groupLimit * 2 : 256;
      sGroup *groups = (sGroup *)realloc(s_groups, limit * sizeof(*groups));
      if (!groups)
         return 0;
      s_groups = groups;
      s_groupLimit = limit;
   }
   s_groups[s_groupCount] = *group;
   return s_groupCount++;
}

static int GroupOf(const PortalCell *r, int i)
{
   const PortalPolygonCore *poly = &r->poly_list[i];
   sGroup group;
   memset(&group, 0, sizeof(group));
   group.texture = r->render_list[i].texture_id;
   if (IsSky(group.texture))
   {
      group.texture = 0;
      group.kind = kSky;
      return FindGroup(&group);
   }
   group.kind = poly->flags & PORTAL_SPLITS_OBJECT && !IsLit(r, i) ? kWater : kWall;
   group.motion = poly->motion_index;
   if (group.motion)
      group.axis = (uchar)WaterAxis(&portal_cell_motion[group.motion], &r->plane_list[poly->planeid].normal);
   return FindGroup(&group);
}

// The groups of a cell's polygons, and the polygons in the order in which their
// triangles are stored: by kind and group.
static void SortPolygons(const PortalCell *r, ushort *group, uchar *order)
{
   int i, j;
   for (i = 0; i < r->num_render_polys; ++i)
   {
      const int g = GroupOf(r, i);
      group[i] = (ushort)g;
      for (j = i; j > 0; --j)
      {
         const int other = group[order[j - 1]];
         if (s_groups[other].kind < s_groups[g].kind || (s_groups[other].kind == s_groups[g].kind && other <= g))
            break;
         order[j] = order[j - 1];
      }
      order[j] = (uchar)i;
   }
}

// Adds triangles to a cell's runs.
static uint AddRun(sCell *cell, uint next, uint range, int group, int plane)
{
   const int kind = s_groups[group].kind;
   if (!range)
      return next;
   if (cell->runs[kind])
   {
      sRun *last = &s_runs[next - 1];
      const uint vertices = (last->range >> 24) + 1;
      if (last->group == group && last->plane == plane && (last->range & 0xffffff) + vertices == (range & 0xffffff) &&
         vertices + (range >> 24) + 1 <= MAX_RUN)
      {
         last->range += ((range >> 24) + 1) << 24;
         return next;
      }
   }
   s_runs[next].range = range;
   s_runs[next].group = (ushort)group;
   s_runs[next].plane = (uchar)plane;
   ++cell->runs[kind];
   return next + 1;
}

// Which triangles are drawn together. Again when polygons get other textures.
static void MakeRuns(const uint *portals)
{
   ushort group[256];
   uchar order[256];
   uint next = 0, black = 0;
   int cell, i, blackGroup;
   sGroup all;
   memset(&all, 0, sizeof(all));
   all.kind = kBlack;
   blackGroup = FindGroup(&all);
   for (cell = 0; cell < wr_num_cells; ++cell)
   {
      const PortalCell *r = WR_CELL(cell);
      sCell *c = &s_cells[cell];
      c->run = next;
      memset(c->runs, 0, sizeof(c->runs));
      SortPolygons(r, group, order);
      for (i = 0; i < r->num_render_polys; ++i)
      {
         const int p = order[i];
         next = AddRun(c, next, s_polygons[c->polygon + p].range, group[p],
            s_groups[group[p]].kind == kWater ? r->poly_list[p].planeid : 0);
      }
      for (i = 0; i < r->num_portal_polys; ++i)
         next = AddRun(c, next, portals[black++], blackGroup, 0);
   }
   s_skyId = portal_sky_id;
   s_texturesChanged = FALSE;
}

// ---- Making the triangles -----------------------------------------------------------

typedef struct
{
   sPs3WorldVertex *vertices;
   uint count, limit;
   uint *portals; // ranges of the polygons between cells
   int atlasWidth, atlasHeight;
} sBuild;

static uint *s_portals;

// The corners of a polygon, counterclockwise for who sees it.
static int Corners(const PortalCell *r, const PortalPolygonCore *poly, int voff, const Vector **corner, int *index)
{
   const mxs_vector *normal = &r->plane_list[poly->planeid].normal;
   const int n = poly->num_vertices;
   float facing = 0.0f;
   int i;
   for (i = 0; i < n; ++i)
      corner[i] = &r->vpool[r->vertex_list[voff + i]];
   for (i = 1; i < n - 1; ++i)
   {
      const Vector *a = corner[0], *b = corner[i], *c = corner[i + 1];
      const float ux = b->x - a->x, uy = b->y - a->y, uz = b->z - a->z;
      const float vx = c->x - a->x, vy = c->y - a->y, vz = c->z - a->z;
      facing += (uy * vz - uz * vy) * normal->x + (uz * vx - ux * vz) * normal->y + (ux * vy - uy * vx) * normal->z;
   }
   for (i = 0; i < n; ++i)
   {
      index[i] = facing >= 0.0f ? i : n - 1 - i;
      corner[i] = &r->vpool[r->vertex_list[voff + index[i]]];
   }
   return n;
}

static uint AddPolygon(sBuild *build, const sPs3WorldVertex *corner, int n)
{
   const uint first = build->count;
   int i;
   if (n < 3 || build->count + 3 * (n - 2) > build->limit)
      return 0;
   for (i = 1; i < n - 1; ++i)
   {
      build->vertices[build->count++] = corner[0];
      build->vertices[build->count++] = corner[i];
      build->vertices[build->count++] = corner[i + 1];
   }
   return (build->count - first - 1) << 24 | first;
}

static void AddRenderPolygon(sBuild *build, int cell, int i, int voff)
{
   const PortalCell *r = WR_CELL(cell);
   const PortalPolygonCore *poly = &r->poly_list[i];
   const PortalPolygonRenderInfo *render = &r->render_list[i];
   sPolygon *polygon = &s_polygons[s_cells[cell].polygon + i];
   const Vector *corner[256], *anchor = &r->vpool[r->vertex_list[voff + render->texture_anchor]];
   int index[256], n, k;
   sPs3WorldVertex vertex[256];
   const mxs_vector *u = &render->tex_u, *v = &render->tex_v;
   const float u2 = mx_dot_vec(u, u), v2 = mx_dot_vec(v, v), uv = mx_dot_vec(u, v);
   const float determinant = u2 * v2 - uv * uv;
   const float baseU = portal_wrext_u_base[cell] ? portal_wrext_u_base[cell][i] : render->u_base / 4096.0f;
   const float baseV = portal_wrext_v_base[cell] ? portal_wrext_v_base[cell][i] : render->v_base / 4096.0f;
   // A lightmap has four texels for 64 of the texture. Unlit polygons use the
   // white one in the corner.
   float lightU = 1.5f, lightV = 1.5f, lightScale = 0.0f;
   if (polygon->x)
   {
      const PortalLightMap *light = &r->light_list[i];
      lightU = polygon->x + 1.5f - light->base_u;
      lightV = polygon->y + 1.5f - light->base_v;
      lightScale = 4.0f;
   }
   n = Corners(r, poly, voff, corner, index);
   for (k = 0; k < n; ++k)
   {
      mxs_vector delta;
      float du, dv, tu = baseU, tv = baseV;
      mx_sub_vec(&delta, corner[k], anchor);
      du = mx_dot_vec(&delta, u);
      dv = mx_dot_vec(&delta, v);
      if (determinant != 0.0f)
      {
         tu += (v2 * du - uv * dv) / determinant;
         tv += (u2 * dv - uv * du) / determinant;
      }
      vertex[k].position[0] = corner[k]->x;
      vertex[k].position[1] = corner[k]->y;
      vertex[k].position[2] = corner[k]->z;
      vertex[k].uv[0] = tu;
      vertex[k].uv[1] = tv;
      vertex[k].light[0] = (lightU + tu * lightScale) / build->atlasWidth;
      vertex[k].light[1] = (lightV + tv * lightScale) / build->atlasHeight;
   }
   polygon->range = AddPolygon(build, vertex, n);
}

static uint AddPortal(sBuild *build, const PortalCell *r, const PortalPolygonCore *poly, int voff)
{
   const Vector *corner[256];
   int index[256], n = Corners(r, poly, voff, corner, index), k;
   sPs3WorldVertex vertex[256];
   for (k = 0; k < n; ++k)
   {
      memset(&vertex[k], 0, sizeof(vertex[k]));
      vertex[k].position[0] = corner[k]->x;
      vertex[k].position[1] = corner[k]->y;
      vertex[k].position[2] = corner[k]->z;
   }
   return AddPolygon(build, vertex, n);
}

// Finds places for all lightmaps: rows of them, the highest ones first.
static BOOL PlaceLightmaps(sBuild *build, int width, uint polygons)
{
   uint *order = (uint *)malloc((polygons + 1) * sizeof(*order));
   uint start[256 + 1];
   uint i, lit = 0;
   int x = 3, y = 0, row = 3, cell; // the first 3x3 texels are white
   if (!order)
      return FALSE;
   memset(start, 0, sizeof(start));
   for (cell = 0; cell < wr_num_cells; ++cell)
   {
      const PortalCell *r = WR_CELL(cell);
      for (i = 0; i < r->num_render_polys; ++i)
         if (IsLit(r, i))
         {
            ++start[255 - r->light_list[i].h];
            ++lit;
         }
   }
   {
      uint sum = 0;
      for (i = 0; i <= 256; ++i)
      {
         const uint count = start[i];
         start[i] = sum;
         sum += count;
      }
   }
   for (cell = 0; cell < wr_num_cells; ++cell)
   {
      const PortalCell *r = WR_CELL(cell);
      for (i = 0; i < r->num_render_polys; ++i)
         if (IsLit(r, i))
            order[start[255 - r->light_list[i].h]++] = s_cells[cell].polygon + i;
   }
   for (i = 0; i < lit; ++i)
   {
      sPolygon *polygon = &s_polygons[order[i]];
      const PortalLightMap *light =
         &WR_CELL(polygon->cell)->light_list[order[i] - s_cells[polygon->cell].polygon];
      if (x + light->w + 2 > width)
      {
         x = 0;
         y += row;
         row = 0;
      }
      if (row < light->h + 2)
         row = light->h + 2;
      // x == 0 would mean "none"; the first place is never used by one.
      polygon->x = (ushort)(x ? x : 1);
      polygon->y = (ushort)y;
      x = polygon->x + light->w + 2;
   }
   free(order);
   build->atlasWidth = width;
   build->atlasHeight = (y + row + 15) & ~15;
   return build->atlasHeight <= 4096;
}

// ---- Lightmaps --------------------------------------------------------------------

static void WriteLightmap(uint index)
{
   static uchar sum[MAX_LIGHT_TEXELS * 4] __attribute__((aligned(16)));
   const sPolygon *polygon = &s_polygons[index];
   const PortalCell *r = WR_CELL(polygon->cell);
   const PortalLightMap *light;
   const uchar *texels;
   int size;
   if (!polygon->x)
      return;
   light = &r->light_list[index - s_cells[polygon->cell].polygon];
   texels = (const uchar *)(light->dynamic_light ? light->dynamic_light : light->data);
   size = light->h * light->pixel_row * 4;
   if (light->anim_light_bitmask && r->anim_light_index_list && portal_anim_light_intensity && size <= (int)sizeof(sum))
   {
      const uchar *layer = (const uchar *)light->data;
      const ushort *lamp = r->anim_light_index_list;
      uint mask;
      memcpy(sum, texels, size);
      for (mask = light->anim_light_bitmask; mask; mask >>= 1, ++lamp)
         if (mask & 1)
         {
            layer += size;
            if (portal_anim_light_intensity[*lamp])
               Ps3SceneAddLight(sum, layer, size, portal_anim_light_intensity[*lamp]);
         }
      texels = sum;
   }
   Ps3SceneWriteLight(polygon->x, polygon->y, texels, light->w, light->h, light->pixel_row);
}

static void UpdateFlickering(const int *cells, int count)
{
   int i, k;
   for (i = 0; i < count; ++i)
   {
      PortalCell *r = WR_CELL(cells[i]);
      const uint changed = r->changed_anim_light_bitmask;
      if (!changed)
         continue;
      r->changed_anim_light_bitmask = 0;
      if (r->light_list)
         for (k = 0; k < r->num_render_polys; ++k)
            if (r->light_list[k].anim_light_bitmask & changed)
               WriteLightmap(s_cells[cells[i]].polygon + k);
   }
}

static void WriteDynamic(PortalLightMap *light)
{
   // The number was put there by BuildWorld().
   if (!light->ps3_polygon || s_dynamicCount == MAX_DYNAMIC)
      return;
   WriteLightmap(light->ps3_polygon - 1);
   s_dynamic[s_dynamicCount++] = light->ps3_polygon - 1;
}

static void UpdateMoving(void)
{
   int i;
   for (i = 0; i < s_dynamicCount; ++i)
   {
      const sPolygon *polygon = &s_polygons[s_dynamic[i]];
      const PortalLightMap *light =
         &WR_CELL(polygon->cell)->light_list[s_dynamic[i] - s_cells[polygon->cell].polygon];
      if (!light->dynamic_light)
         WriteLightmap(s_dynamic[i]);
   }
   s_dynamicCount = 0;
   portal_visit_dynamic_lm(WriteDynamic);
}

// ---- Sky --------------------------------------------------------------------------

static void MakeSky(void)
{
   // The engine's faces of the cube look up, down, to +y, -x, -y and +x.
   static const int kFace[6] = {255, 253, 250, 251, 252, 254};
   unsigned char *face[6];
   int i, size = 0;
   s_skyPalette = lgd3d_palette_changes();
   for (i = 0; i < 6; ++i)
   {
      const r3s_texture texture = portal_get_texture(kFace[i]);
      face[i] = NULL;
      if (!texture || texture->w != texture->h || (size && texture->w != size))
         continue;
      size = texture->w;
      face[i] = lgd3d_texture_pixels(texture);
   }
   if (size)
      Ps3SceneCreateSky((const unsigned char *const *)face, size);
   for (i = 0; i < 6; ++i)
      free(face[i]);
}

// ---- The level --------------------------------------------------------------------

static void FreeTables(void)
{
   free(s_cells);
   free(s_polygons);
   free(s_runs);
   free(s_visible);
   free(s_ranges);
   free(s_portals);
   free(s_batchOf);
   free(s_batches);
   free(s_batchKey);
   free(s_flows);
   s_cells = NULL;
   s_polygons = NULL;
   s_runs = NULL;
   s_visible = NULL;
   s_ranges = NULL;
   s_portals = NULL;
   s_batchOf = NULL;
   s_batches = NULL;
   s_batchKey = NULL;
   s_flows = NULL;
   s_groupCount = 0;
}

// For each group; there can be more of them when textures change.
static BOOL MakeBatchTables(void)
{
   static int size;
   if (s_batchOf && s_groupCount <= size)
      return TRUE;
   free(s_batchOf);
   free(s_batches);
   free(s_batchKey);
   free(s_flows);
   size = s_groupCount + 64;
   s_batchOf = (short *)malloc(size * 2 * sizeof(*s_batchOf));
   s_batches = (sPs3WorldBatch *)malloc(size * 2 * sizeof(*s_batches));
   s_batchKey = (ushort *)malloc(size * 2 * sizeof(*s_batchKey));
   s_flows = malloc(size * 2 * sizeof(*s_flows));
   if (!s_batchOf || !s_batches || !s_batchKey || !s_flows)
      return FALSE;
   memset(s_batchOf, 0xff, size * 2 * sizeof(*s_batchOf));
   return TRUE;
}

static BOOL BuildWorld(void)
{
   const uint64_t start = Ps3Ticks();
   static const uchar white[4] = {255, 255, 255, 255};
   sBuild build;
   uint polygons = 0, portals = 0, portal = 0, i;
   int cell;
   BOOL ok;

   memset(&build, 0, sizeof(build));
   for (cell = 0; cell < wr_num_cells; ++cell)
   {
      const PortalCell *r = WR_CELL(cell);
      int voff = 0;
      for (i = 0; i < r->num_render_polys; voff += r->poly_list[i++].num_vertices)
         if (r->poly_list[i].num_vertices >= 3)
            build.limit += 3 * (r->poly_list[i].num_vertices - 2);
      for (i = 0; i < r->num_portal_polys; ++i)
         if (r->portal_poly_list[i].num_vertices >= 3)
            build.limit += 3 * (r->portal_poly_list[i].num_vertices - 2);
      polygons += r->num_render_polys;
      portals += r->num_portal_polys;
   }
   if (!polygons || build.limit >= 1 << 24)
      return FALSE;

   s_cells = (sCell *)calloc(wr_num_cells, sizeof(*s_cells));
   s_polygons = (sPolygon *)calloc(polygons, sizeof(*s_polygons));
   s_runs = (sRun *)malloc((polygons + portals) * sizeof(*s_runs));
   s_visible = malloc((polygons + portals) * sizeof(*s_visible));
   s_ranges = (uint *)malloc((polygons + portals) * sizeof(*s_ranges));
   s_portals = (uint *)calloc(portals + 1, sizeof(*s_portals));
   build.vertices = (sPs3WorldVertex *)malloc(build.limit * sizeof(*build.vertices));
   ok = s_cells && s_polygons && s_runs && s_visible && s_ranges && s_portals && build.vertices;
   if (ok)
   {
      uint next = 0;
      for (cell = 0; cell < wr_num_cells; ++cell)
      {
         const PortalCell *r = WR_CELL(cell);
         s_cells[cell].polygon = next;
         for (i = 0; i < r->num_render_polys; ++i)
         {
            s_polygons[next].cell = cell;
            if (r->light_list)
               r->light_list[i].ps3_polygon = next + 1;
            ++next;
         }
      }
      ok = PlaceLightmaps(&build, 1024, polygons) || PlaceLightmaps(&build, 2048, polygons) ||
         PlaceLightmaps(&build, 4096, polygons);
   }
   if (ok)
   {
      for (cell = 0; cell < wr_num_cells; ++cell)
      {
         const PortalCell *r = WR_CELL(cell);
         ushort group[256];
         uchar order[256];
         int offset[256], voff = 0;
         for (i = 0; i < r->num_render_polys; ++i)
         {
            offset[i] = voff;
            voff += r->poly_list[i].num_vertices;
         }
         SortPolygons(r, group, order);
         for (i = 0; i < r->num_render_polys; ++i)
            AddRenderPolygon(&build, cell, order[i], offset[order[i]]);
         voff = r->portal_vertex_list;
         for (i = 0; i < r->num_portal_polys; ++i)
         {
            s_portals[portal++] = AddPortal(&build, r, &r->portal_poly_list[i], voff);
            voff += r->portal_poly_list[i].num_vertices;
         }
      }
      MakeRuns(s_portals);
      ok = MakeBatchTables() &&
         Ps3SceneCreateWorld(build.vertices, build.count, build.atlasWidth, build.atlasHeight);
   }
   free(build.vertices);
   if (!ok)
   {
      Ps3Log("[world] no room for the level's triangles\n");
      FreeTables();
      return FALSE;
   }
   Ps3SceneWriteLight(0, 0, white, 1, 1, 1);
   for (i = 0; i < polygons; ++i)
      WriteLightmap(i);
   for (cell = 0; cell < wr_num_cells; ++cell)
      WR_CELL(cell)->changed_anim_light_bitmask = 0;
   s_dynamicCount = 0;
   MakeSky();
   {
      const uint64_t middle = Ps3Ticks();
      for (i = 0; i < (uint)s_groupCount; ++i)
         if (s_groups[i].kind == kWall)
            lgd3d_use_texture(portal_get_texture(s_groups[i].texture));
      Ps3Log("[world] %d cells, %u polygons, %u between cells, %u triangles, %d groups, lightmaps %dx%d: "
         "%.0f ms, textures %.0f ms\n", wr_num_cells, polygons, portals, build.count / 3, s_groupCount,
         build.atlasWidth, build.atlasHeight, Ps3TicksToMs(middle - start), Ps3TicksToMs(Ps3Ticks() - middle));
   }
   {
      // The engine has loaded the objects as well.
      const uint64_t middle = Ps3Ticks();
      const int textures = lgd3d_texture_count();
      objmodelPrepareAll();
      Ps3Log("[world] models: %.0f ms, %d textures\n", Ps3TicksToMs(Ps3Ticks() - middle),
         lgd3d_texture_count() - textures);
   }
   return TRUE;
}

void Ps3WorldFree(void)
{
   if (s_state == kReady)
   {
      FreeTables();
      Ps3SceneFreeWorld();
   }
   s_state = kNothing;
   s_waterCount = s_waterNext = 0;
   s_dynamicCount = 0;
}

void Ps3WorldTexturesChanged(void)
{
   s_texturesChanged = TRUE;
}

int Ps3WorldReady(void)
{
   if (!s_enabled)
      return FALSE;
   if (s_state == kNothing)
      s_state = BuildWorld() ? kReady : kFailed;
   if (s_state != kReady)
      return FALSE;
   if (s_texturesChanged || s_skyId != portal_sky_id)
   {
      MakeRuns(s_portals);
      if (!MakeBatchTables())
         return FALSE;
   }
   if (s_skyPalette != lgd3d_palette_changes())
      MakeSky();
   return TRUE;
}

// ---- A frame ----------------------------------------------------------------------

void Ps3WorldGetView(sPs3View *view)
{
   const mxs_trans *camera = r3_get_view_trans();
   const float across = r3_get_zoom();
   const float up = across * grd_bm.w / (grd_bm.h * r3_get_aspect());
   double near, far;
   int i;
   for (i = 0; i < 3; ++i)
   {
      view->position[i] = camera->vec.el[i];
      view->forward[i] = camera->mat.vec[0].el[i];
      view->right[i] = -camera->mat.vec[1].el[i] * across;
      view->up[i] = camera->mat.vec[2].el[i] * up;
   }
   lgd3d_get_znearfar(&near, &far);
   view->depthScale = (float)(far / (far - near));
   view->depthOffset = (float)near * view->depthScale;
   for (i = 0; i < 3; ++i)
      view->fogColor[i] = portal_fog_color[i] / 255.0f;
   view->fogDistance = portal_fog_on ? portal_fog_dist : 0.0f;
}

// U and V of a texture that is projected along an axis and turns around a point.
static void GetFlow(const sGroup *group, const grs_bitmap *bitmap, float scale, float (*flow)[4])
{
   const PortalCellMotion *motion = &portal_cell_motion[group->motion];
   const int a = group->axis == MEDIUM_AXIS_X ? 1 : group->axis == MEDIUM_AXIS_Y ? 2 : 0;
   const int b = (a + 1) % 3;
   const float cosine = mx_cos(motion->angle) * 0.25f, sine = mx_sin(motion->angle) * 0.25f;
   const float u = 64.0f / bitmap->w * scale, v = 64.0f / bitmap->h * scale;
   memset(flow, 0, 2 * sizeof(*flow));
   flow[0][a] = cosine * u;
   flow[0][b] = sine * u;
   flow[1][a] = sine * v;
   flow[1][b] = -cosine * v;
   flow[0][3] = -(motion->center.el[a] * flow[0][a] + motion->center.el[b] * flow[0][b]);
   flow[1][3] = -(motion->center.el[a] * flow[1][a] + motion->center.el[b] * flow[1][b]);
   // A large number of repetitions would cost precision.
   flow[0][3] -= floorf(flow[0][3]);
   flow[1][3] -= floorf(flow[1][3]);
}

static void SetMapping(sPs3WorldBatch *batch, const sGroup *group, const grs_bitmap *bitmap, float scale,
   float (*flow)[4])
{
   scale /= portal_worldrep_texture_scale;
   batch->uvScale[0] = 64.0f / bitmap->w * scale;
   batch->uvScale[1] = 64.0f / bitmap->h * scale;
   batch->flow = NULL;
   if (group->motion && portal_cell_motion[group->motion].in_motion)
   {
      GetFlow(group, bitmap, scale, flow);
      batch->flow = (const float (*)[4])flow;
   }
}

// The near plane cuts open what is closer to the eye. These cells have walls that may be:
// they are drawn twice, see ps3_scene.h.
static int FindNearCells(int start, int *near)
{
   int cells[16], count = 1, found = 0, i, j;
   float distance[256];
   cells[0] = start;
   for (i = 0; i < count; ++i)
   {
      const PortalCell *r = WR_CELL(cells[i]);
      for (j = 0; j < r->num_planes; ++j)
      {
         distance[j] = mx_dot_vec(&r->plane_list[j].normal, &portal_camera_loc) + r->plane_list[j].plane_constant;
         if (distance[j] < -PS3_NEAR_REACH)
            break;
      }
      if (j < r->num_planes)
         continue;
      for (j = 0; j < r->num_render_polys; ++j)
      {
         const float d = distance[r->poly_list[j].planeid];
         if (d > 0.0f && d < PS3_NEAR_REACH)
         {
            near[found++] = cells[i];
            break;
         }
      }
      // The neighbour's walls may be as close.
      for (j = 0; j < r->num_portal_polys; ++j)
      {
         const PortalPolygonCore *portal = &r->portal_poly_list[j];
         int k = 0;
         if (distance[portal->planeid] >= PS3_NEAR_REACH || count == 16)
            continue;
         while (k < count && cells[k] != portal->destination)
            ++k;
         if (k == count)
            cells[count++] = portal->destination;
      }
   }
   return found;
}

typedef struct
{
   const uint *ranges;
   int count;
} sSkyRanges;

// Sorts the polygons of these cells by what they are covered with. The result is the
// number of batches. Those of the sky come back in "sky": without and with fog.
static int CollectBatches(const int *cells, int count, sSkyRanges *sky)
{
   int batches = 0, visible = 0, result = 0, i;
   uint first = 0;
   memset(sky, 0, 2 * sizeof(*sky));

   // The runs of all cells, and which batch they belong to.
   for (i = 0; i < count; ++i)
   {
      const PortalCell *r = WR_CELL(cells[i]);
      const sCell *c = &s_cells[cells[i]];
      const int fog = portal_fog_on && CELL_FLAGS(r) & CELL_FOG;
      const sRun *run = &s_runs[c->run], *end = run + c->runs[kWall];
      int part;
      for (part = 0; part < 3; ++part)
      {
         for (; run < end; ++run)
         {
            const int key = run->group * 2 + fog;
            int batch = s_batchOf[key];
            if (batch < 0)
            {
               batch = batches++;
               s_batchOf[key] = (short)batch;
               s_batchKey[batch] = (ushort)key;
               s_batches[batch].count = 0;
            }
            ++s_batches[batch].count;
            s_visible[visible].range = run->range;
            s_visible[visible++].batch = (ushort)batch;
         }
         if (part == 0)
            end = run + c->runs[kSky];
         else if (part == 1)
         {
            // Behind a closed door and where the fog ends everything is black.
            run = end + c->runs[kWater];
            end = r->flags & CELL_OBSCURED ? run + c->runs[kBlack] : run;
         }
      }
   }

   for (i = 0; i < batches; ++i)
   {
      s_batches[i].ranges = &s_ranges[first];
      first += s_batches[i].count;
      s_batches[i].count = 0;
   }
   for (i = 0; i < visible; ++i)
   {
      sPs3WorldBatch *batch = &s_batches[s_visible[i].batch];
      ((uint *)batch->ranges)[batch->count++] = s_visible[i].range;
   }

   for (i = 0; i < batches; ++i)
   {
      const int key = s_batchKey[i];
      const sGroup *group = &s_groups[key >> 1];
      sPs3WorldBatch *batch = &s_batches[result];
      s_batchOf[key] = -1;
      if (group->kind == kSky)
      {
         sky[key & 1].ranges = s_batches[i].ranges;
         sky[key & 1].count = s_batches[i].count;
         continue;
      }
      *batch = s_batches[i];
      batch->fog = key & 1;
      batch->cutout = FALSE;
      batch->texture = NULL;
      batch->flow = NULL;
      batch->uvScale[0] = batch->uvScale[1] = 1.0f;
      if (group->kind != kBlack)
      {
         const r3s_texture bitmap = portal_get_texture(group->texture);
         if (!bitmap)
            continue;
         batch->texture = lgd3d_use_texture(bitmap);
         batch->cutout = (bitmap->flags & BMF_TRANS) != 0;
         SetMapping(batch, group, bitmap, 1.0f, s_flows[result]);
      }
      ++result;
   }
   return result;
}

static int s_listCells;

// How far a place is outside a cell, 0 if it is inside.
static float DistanceToCell(const PortalCell *r, const mxs_vector *place)
{
   float most = 0.0f;
   int i;
   for (i = 0; i < r->num_planes; ++i)
   {
      const float outside = -(mx_dot_vec(&r->plane_list[i].normal, place) + r->plane_list[i].plane_constant);
      if (outside > most)
         most = outside;
   }
   return most;
}

void Ps3WorldDraw(const int *cells, int count)
{
   sPs3View view;
   sSkyRanges sky[2];
   int near[16], nearCount, batches, i;
   double nearPlane, farPlane;

   for (i = 0; i < count && s_listCells; ++i)
   {
      const PortalCell *r = WR_CELL(cells[i]);
      Ps3Log("[world] draws cell %d, flags %x, at %.1f %.1f %.1f, radius %.1f, %d walls, %d portals, %.2f from the camera\n",
         cells[i], r->flags, r->sphere_center.x, r->sphere_center.y, r->sphere_center.z, r->sphere_radius,
         r->num_render_polys, r->num_portal_polys, DistanceToCell(r, &portal_camera_loc));
   }
   s_listCells = FALSE;
   lgd3d_get_znearfar(&nearPlane, &farPlane);
   if (nearPlane != NEAR_PLANE || farPlane != FAR_PLANE)
      SetZNearFar(NEAR_PLANE, FAR_PLANE);
   UpdateFlickering(cells, count);
   UpdateMoving();
   Ps3WorldGetView(&view);

   nearCount = FindNearCells(cells[0], near);
   if (nearCount && Ps3SceneBegin(&view, TRUE))
      Ps3SceneDrawWorld(s_batches, CollectBatches(near, nearCount, sky));

   batches = CollectBatches(cells, count, sky);
   if (!Ps3SceneBegin(&view, FALSE))
      return;
   Ps3SceneDrawWorld(s_batches, batches);

   if ((sky[0].count || sky[1].count) && !bRenderNewSky)
   {
      const BOOL stars = portal_sky_id >= 0;
      if (stars)
         portal_get_texture(portal_sky_id); // tells the engine that it has to draw them
      for (i = 0; i < 2; ++i)
         if (!stars || ptsky_type != PTSKY_NONE)
            Ps3SceneDrawSky(sky[i].ranges, sky[i].count, i, !stars);
   }
}

int Ps3WorldNearestCell(const mxs_vector *place, int cell)
{
   static int last = -1;
   float best = 1e30f;
   int i;
   if (cell >= 0)
      return last = cell;
   // Behind the wall of the room where it was.
   if (last >= 0 && last < wr_num_cells && DistanceToCell(WR_CELL(last), place) < 2.0f)
      return last;
   for (i = 0; i < wr_num_cells; ++i)
   {
      const PortalCell *r = WR_CELL(i);
      const float reach = best + r->sphere_radius;
      float distance;
      if (mx_dist2_vec(&r->sphere_center, place) >= reach * reach)
         continue;
      distance = DistanceToCell(r, place);
      if (distance < best)
      {
         best = distance;
         last = i;
      }
   }
   return best < 1e30f ? last : cell; // while a level is loaded there are no cells
}

void Ps3WorldQueueWater(int cell)
{
   const PortalCell *r = WR_CELL(cell);
   const sCell *c = &s_cells[cell];
   const sRun *run = &s_runs[c->run + c->runs[kWall] + c->runs[kSky]], *end = run + c->runs[kWater];
   for (; run < end; ++run)
   {
      const PortalPlane *plane = &r->plane_list[run->plane];
      const float distance = mx_dot_vec(&plane->normal, &portal_camera_loc) + plane->plane_constant;
      if (distance <= 0.0f || s_waterCount == MAX_WATER)
         continue;
      s_water[s_waterCount].range = run->range;
      s_water[s_waterCount].group = run->group;
      s_water[s_waterCount].fog = portal_fog_on && CELL_FLAGS(r) & CELL_FOG;
      s_water[s_waterCount].near = distance < PS3_NEAR_REACH;
      ++s_waterCount;
      if (portal_queue_water_poly)
         portal_queue_water_poly();
   }
}

int Ps3WorldDrawWater(int count)
{
   sPs3View view;
   if (!s_waterCount)
      return FALSE;
   Ps3WorldGetView(&view);
   for (; count > 0 && s_waterNext < s_waterCount; --count, ++s_waterNext)
   {
      const sGroup *group = &s_groups[s_water[s_waterNext].group];
      const r3s_texture bitmap = portal_get_texture(group->texture);
      float flow[2][4];
      sPs3WorldBatch batch;
      if (!bitmap)
         continue;
      memset(&batch, 0, sizeof(batch));
      gr_set_fill_type(FILL_BLEND);
      portal_set_water_palette(bitmap);
      batch.texture = lgd3d_use_texture(bitmap);
      gr_set_fill_type(FILL_NORM);
      SetMapping(&batch, group, bitmap, hw_water_tex_scale, flow);
      batch.ranges = &s_water[s_waterNext].range;
      batch.count = 1;
      batch.fog = s_water[s_waterNext].fog;
      if (s_water[s_waterNext].near && Ps3SceneBegin(&view, TRUE))
         Ps3SceneDrawWater(&batch);
      if (Ps3SceneBegin(&view, FALSE))
         Ps3SceneDrawWater(&batch);
   }
   if (s_waterNext == s_waterCount)
      s_waterNext = s_waterCount = 0;
   return TRUE;
}

// The cells that have polygons of a kind: where to look at water, for example.
static void ListCells(int kind)
{
   int cell, found = 0;
   if (s_state != kReady || kind < 0 || kind >= kKinds)
      return;
   for (cell = 0; cell < wr_num_cells; ++cell)
      if (s_cells[cell].runs[kind])
      {
         const PortalCell *r = WR_CELL(cell);
         if (++found <= 40)
            Ps3Log("[world] cell %d at %.0f %.0f %.0f, radius %.0f\n", cell, r->sphere_center.x, r->sphere_center.y,
               r->sphere_center.z, r->sphere_radius);
      }
   Ps3Log("[world] %d cells of kind %d\n", found, kind);
}

int Ps3WorldCommand(const char *name, const char *arguments)
{
   int cell;
   if (!strcmp(name, "fog"))
   {
      int red = 90, green = 90, blue = 120, before = 0;
      if (sscanf(arguments, "%f %d %d %d", &portal_fog_dist, &red, &green, &blue) < 1)
         return TRUE;
      portal_fog_on = portal_fog_dist > 0.0f;
      portal_fog_color[0] = red, portal_fog_color[1] = green, portal_fog_color[2] = blue;
      for (cell = 0; cell < wr_num_cells; ++cell)
      {
         before += WR_CELL(cell)->flags & CELL_FOG ? 1 : 0;
         WR_CELL(cell)->flags |= CELL_FOG;
      }
      Ps3Log("[world] fog, %d of %d cells had it before\n", before, wr_num_cells);
      return TRUE;
   }
   if (strcmp(name, "world"))
      return FALSE;
   if (!strncmp(arguments, "list ", 5))
   {
      ListCells(atoi(arguments + 5));
      return TRUE;
   }
   if (!strcmp(arguments, "cells"))
   {
      s_listCells = TRUE;
      return TRUE;
   }
   s_enabled = atoi(arguments) != 0;
   // Only the one that draws has heard of the lights that were switched meanwhile.
   for (cell = 0; cell < wr_num_cells; ++cell)
      WR_CELL(cell)->changed_anim_light_bitmask = ~0u;
   Ps3Log("[world] drawn by %s\n", s_enabled ? "the RSX" : "the engine");
   return TRUE;
}
