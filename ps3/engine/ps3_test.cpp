// Commands of the remote console that need the game's world (ps3_events.cpp has
// the others). For tests: they bring the player to a place, follow objects and
// start scripts.
//
//   !go x y z [heading]    puts the player there (feet, degrees)
//   !cell n [heading pitch] the same, with the eyes in the middle of a cell
//   !stand n [heading pitch]   puts the player on the floor at one of the places
//                          where the AI can walk
//   !visit n [kind]        puts the player before an object of the level, facing it;
//                          kind 1: one of its models, 2: a creature, 5: particles,
//                          7: something one can see through as a whole (the number
//                          is taken modulo how many there are)
//   !look heading [pitch]  turns the player's view
//   !face id [left up]     turns it to the middle of an object (0 = the one visited last), or so many degrees
//                          beside it; for creatures the bow's sight to the chest
//   !own                 is the table of what each object has itself complete?
//   !objects type [count]  makes objects of this type and deletes them: how long does it take?
//   !where id ...          prints place, facing and speed of objects (0: player)
//                          and how far the middle of the view is from them, or the
//                          bow's sight from a creature's chest
//   !follow id ms times    prints that every ms milliseconds
//   !joints id             prints where a creature's joints are, seen from its hips
//                          (feet ahead, to its left and up) and from the middle of
//                          the view (tangents to the right and down)
//   !particles             lists the groups of particles
//   !near feet             lists the objects with physics around the player
//   !take id ...           puts objects into the player's inventory
//   !give type             a new object of this type for the inventory, and in the hand
//   !send id message       sends a script message, for example TurnOn
//   !walk id x y x y       lets an AI walk to and fro between two places
//   !env NAME [value]      sets an environment variable
//   !osm [0|1|2]           who runs the mission's scripts: osm32cpu.cpp (slow),
//                          osm32core.cpp, or that one with every instruction
//                          compared (very slow), and how much they have done
//   !osmtrace 0|1          prints what the scripts do
//   !paths [0|1|2]         who finds the creatures' ways: the engine, ps3_paths.cpp, or
//                          both, compared, and how much they have done
//   !paths test n          n searches between places all over the level, compared
//   !rooms [0|1]           who follows the sounds from room to room: the engine or ps3_rooms.cpp
//   !rooms test n          n sounds all over the level, compared
//   !god 0|1               the player's wounds heal at once, for long measurements
//   !mouse x y             puts the menus' cursor there: then Cross presses the button
//   !hang                  never returns, see ps3_watch.cpp
//   !crash                 writes to memory that does not exist, see ps3_watch.cpp
//   !noise ms times        starts a sound every ms milliseconds, one of eight that
//                          differ in length: the heap must not grow by it
//   !clock 0|1             stops the game's time or lets it go on, for two pictures
//                          of the same moment
//   !cast x y x y          walks along the AI's cells from one point to the other
//   !path x y x y          the way an AI would take

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <ps3_base.h>
#include <osm_emu/osm32core.h>
#include <osm_emu/osm32env.h>
void Ps3DonorsCompare(int step); // src/object/trait.cpp
void Ps3OwnCheck();              // ps3_own.cpp
void Ps3CountScripts(int *objects, int *scripts, int *notBegun); // libsrc/script/scrptman.cpp

#include <lg.h>
#include <comtools.h>
#include <appagg.h>
#include <matrix.h>

#include <objtype.h>
#include <objpos.h>
#include <iobjsys.h>
#include <osysbase.h>

#include <phcore.h>
#include <phmods.h>
#include <phmod.h>
#include <phmodsph.h>
#include <physapi.h>
#include <camera.h>
#include <playrobj.h>
#include <simtime.h>

#include <creatext.h>
#include <crjoint.h>

#include <drkplinv.h>

#include <port.h>
#include <wrfunc.h>
#include <rendprop.h>
#include <pgrpprop.h>
#include <parttype.h>
#include <mnumprop.h>
#include <objmodel.h>
#include <mds.h>

#include <traitman.h>
#include <traitbas.h>

#include <scrptapi.h>
#include <scrptmsg.h>

#include <appsfx.h>

#include <mouse.h>
#include <objhp.h>

#include <aiscrabl.h>
#include <aipathdb.h>
#include <aipthcst.h>
#include <aipthedg.h>
#include <aipthloc.h>
#include <aiapipth.h>
#include <ps3_paths.h>
#include <ps3_rooms.h>

// Must be last header
#include <dbmem.h>

#define UNIT_DEGREES (360.0f / 65536.0f)

#ifdef DARK_PLATFORM_PS3
// bowaim.cpp
EXTERN BOOL BowAimPlace(ObjID obj, float *left, float *up, float *dist);
void Ps3StopClock(bool stop); // ps3_platform.cpp
#else
static BOOL BowAimPlace(ObjID, float *, float *, float *) { return FALSE; }
static void Ps3StopClock(bool) {}
#endif

static struct
{
   ObjID    obj;
   int      step;     // ms
   int      left;     // prints still to come
   tSimTime next;
} g_follow;

static BOOL g_god;

// The middle of what the physics knows of an object.
static void Middle(ObjID obj, mxs_vector *place)
{
   cPhysModel *model = g_PhysModels.Get(obj);
   if (model && model->GetType(0) == kPMT_Sphere && model->NumSubModels() > 1)
   {
      mx_add_vec(place, &model->GetLocationVec(0), &model->GetLocationVec(1));
      mx_scaleeq_vec(place, 0.5f);
   }
   else
      *place = ObjPosGet(obj)->loc.vec;
}

// The direction from the player's eye to an object: heading and pitch in
// degrees (up is positive).
static void Direction(ObjID obj, float *heading, float *pitch)
{
   mxs_vector eye, place;
   mxs_angvec facing;
   CameraGetLocation(PlayerCamera(), &eye, &facing);
   Middle(obj, &place);
   mx_subeq_vec(&place, &eye);
   *heading = atan2f(place.y, place.x) * 57.29578f;
   *pitch = atan2f(place.z, sqrtf(place.x * place.x + place.y * place.y)) * 57.29578f;
}

static float Half(float degrees)          // to -180 .. 180
{
   while (degrees > 180.0f)
      degrees -= 360.0f;
   while (degrees < -180.0f)
      degrees += 360.0f;
   return degrees;
}

static struct
{
   ObjID      ai;
   ObjID      goal[2];
   int        to;
   mxs_vector last;     // where it was
   tSimTime   when;
} g_walk;

static ObjID Marker(float x, float y, float z)
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   const ObjID kind = pObjSys->GetObjectNamed("Marker");
   if (kind == OBJ_NULL)
      return OBJ_NULL;
   const ObjID obj = pObjSys->BeginCreate(kind, kObjectConcrete);
   if (obj == OBJ_NULL)
      return OBJ_NULL;
   mxs_vector place;
   mxs_angvec facing;
   mx_mk_vec(&place, x, y, z);
   mx_mk_angvec(&facing, 0, 0, 0);
   ObjPosUpdate(obj, &place, &facing);
   pObjSys->EndCreate(obj);
   return obj;
}

static void Walk(void)
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   const ObjID goal = g_walk.goal[g_walk.to];
   if (g_walk.ai == OBJ_NULL || !pObjSys->Exists(g_walk.ai) || !pObjSys->Exists(goal))
      return;
   cAIBasicScript *script = cAIBasicScript::AccessBasicScript(g_walk.ai);
   if (script)
      script->GotoObjLoc(goal, kAIS_Normal, kAIP_VeryHigh, cMultiParm());
}

static void Print(ObjID obj)
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   const ObjPos *pos = pObjSys->Exists(obj) ? ObjPosGet(obj) : NULL;
   if (!pos)
   {
      printf("[test] %d: no such object\n", obj);
      return;
   }
   mxs_vector speed;
   mx_zero_vec(&speed);
   if (PhysObjHasPhysics(obj))
      PhysGetVelocity(obj, &speed);
   printf("[test] %u: %d at %.2f %.2f %.2f, facing %.1f %.1f %.1f, speed %.2f %.2f %.2f",
          (unsigned)GetSimTime(), obj, pos->loc.vec.x, pos->loc.vec.y, pos->loc.vec.z,
          pos->fac.tz * UNIT_DEGREES, pos->fac.ty * UNIT_DEGREES, pos->fac.tx * UNIT_DEGREES,
          speed.x, speed.y, speed.z);
   float left, up, dist;
   if (obj != PlayerObject() && BowAimPlace(obj, &left, &up, &dist))
      printf(", sight %.2f left %.2f up of its chest (%.2f %.2f ft)", left, up,
             tanf(left / 57.29578f) * dist, tanf(up / 57.29578f) * dist);
   else if (obj != PlayerObject())
   {
      float heading, pitch;
      mxs_vector eye;
      mxs_angvec facing;
      CameraGetLocation(PlayerCamera(), &eye, &facing);
      Direction(obj, &heading, &pitch);
      printf(", view %.2f left %.2f up of it", Half(facing.tz * UNIT_DEGREES - heading),
             Half(-(short)facing.ty * UNIT_DEGREES - pitch));
   }
   printf("\n");
}

static void PrintModel(ObjID obj)
{
   cPhysModel *model = g_PhysModels.Get(obj);
   if (!model)
      return;
   for (int i = 0; i < model->NumSubModels(); i++)
   {
      const mxs_vector &place = model->GetLocationVec(i);
      const int type = model->GetType(i);
      printf("[test]    part %d: type %d, at %.2f %.2f %.2f, radius %.2f\n", i, type, place.x, place.y,
             place.z, type == kPMT_Sphere || type == kPMT_SphereHat ? ((cPhysSphereModel *)model)->GetRadius(i) : 0.0f);
   }
}

static void PrintJoints(ObjID obj)
{
   const ObjPos *pos = ObjPosGet(obj);
   if (!pos || !CreatureExists(obj))
      return;
   const float turn = pos->fac.tz * UNIT_DEGREES / 57.29578f;
   mxs_vector eye;
   mxs_angvec view;
   mxs_matrix mat;
   CameraGetLocation(PlayerCamera(), &eye, &view);
   mx_ang2mat(&mat, &view);
   for (int i = 1; i < kCJ_NumCreatureJoints; i++)
   {
      if (GetCreatureJointID(obj, i) < 0)
         continue;
      mxs_vector d, e;
      mx_sub_vec(&d, &GetCreatureJointPos(obj, i), &pos->loc.vec);
      mx_sub_vec(&e, &GetCreatureJointPos(obj, i), &eye);
      const float ahead = mx_dot_vec(&e, &mat.vec[0]);
      printf("[test]    %-14s %6.2f %6.2f %6.2f, in the view %.4f %.4f\n", g_pJointNames[i],
             d.x * cosf(turn) + d.y * sinf(turn), d.y * cosf(turn) - d.x * sinf(turn), d.z,
             -mx_dot_vec(&e, &mat.vec[1]) / ahead, -mx_dot_vec(&e, &mat.vec[2]) / ahead);
   }
}

// Makes some objects of a type where the player is, and deletes them again.
static void MakeObjects(const char *arguments, ObjID player)
{
   char type[64] = "";
   int count = 10;
   sscanf(arguments, "%63s %d", type, &count);
   AutoAppIPtr_(ObjectSystem, pObjSys);
   const ObjID archetype = pObjSys->GetObjectNamed(type);
   const ObjPos *here = player != OBJ_NULL ? ObjPosGet(player) : NULL;
   if (archetype == OBJ_NULL || !here)
   {
      printf("[test] there is no %s\n", type);
      return;
   }
   const mxs_vector place = here->loc.vec;
   const mxs_angvec facing = here->fac;
   ObjID objects[100];
   int made = 0;
   const uint64_t start = Ps3Ticks();
   while (made < count && made < 100)
   {
      const ObjID obj = pObjSys->BeginCreate(archetype, kObjectConcrete);
      if (obj == OBJ_NULL)
         break;
      ObjPosUpdate(obj, &place, &facing);
      pObjSys->EndCreate(obj);
      objects[made++] = obj;
   }
   const uint64_t middle = Ps3Ticks();
   for (int i = 0; i < made; i++)
      pObjSys->Destroy(objects[i]);
   const uint64_t end = Ps3Ticks();
   if (made)
      printf("[test] %d x %s: %.3f ms each to make, %.3f ms to delete\n", made, type,
             Ps3TicksToMs(middle - start) / made, Ps3TicksToMs(end - middle) / made);
}

static void Give(const char *arguments, ObjID player)
{
   char type[64] = "";
   sscanf(arguments, "%63s", type);
   AutoAppIPtr_(ObjectSystem, pObjSys);
   const ObjID archetype = pObjSys->GetObjectNamed(type);
   const ObjPos *here = player != OBJ_NULL ? ObjPosGet(player) : NULL;
   const ObjID obj = archetype != OBJ_NULL && here ? pObjSys->BeginCreate(archetype, kObjectConcrete) : OBJ_NULL;
   if (obj == OBJ_NULL)
   {
      printf("[test] there is no %s\n", type);
      return;
   }
   const mxs_vector place = here->loc.vec;
   const mxs_angvec facing = here->fac;
   ObjPosUpdate(obj, &place, &facing);
   pObjSys->EndCreate(obj);
   AutoAppIPtr(Inventory);
   const HRESULT added = pInventory->Add(obj), chosen = pInventory->Select(obj);
   printf("[test] gave %s %d: %x, selected: %x\n", type, obj, (unsigned)added, (unsigned)chosen);
}

static void Turn(mxs_angvec *facing, float heading, float pitch)
{
   facing->tx = 0;
   facing->ty = (mxs_ang)(int)(pitch / UNIT_DEGREES);
   facing->tz = (mxs_ang)(int)(heading / UNIT_DEGREES);
}

static void PrintCell(tAIPathCellID id)
{
   const sAIPathCell *cell = g_AIPathDB.GetCell(id);
   printf("[test] cell %u at %.1f %.1f %.1f, flags %x, info %x\n", id, cell->center.x, cell->center.y,
          cell->center.z, cell->pathFlags, *(const unsigned *)AIAddrCellInfo(cell));
   for (int i = cell->firstCell; i < (int)cell->firstCell + cell->cellCount; i++)
   {
      const sAIPathCellLink *link = g_AIPathDB.GetCellLink(i);
      const cMxsVector &a = g_AIPathDB.GetVertex(link->vertex_1), &b = g_AIPathDB.GetVertex(link->vertex_2);
      printf("[test]    to %u: flags %x, ok %x, cost %u, edge %.2f %.2f to %.2f %.2f\n", link->dest,
             g_AIPathDB.GetCell(link->dest)->pathFlags, link->okBits, link->cost, a.x, a.y, b.x, b.y);
   }
}

static void Cast(const char *arguments)
{
   mxs_vector from, to;
   from.z = to.z = 3.0f;
   if (sscanf(arguments, "%f %f %f %f", &from.x, &from.y, &to.x, &to.y) != 4)
      return;
   const tAIPathCellID start = AIFindClosestCell(from, 0, OBJ_NULL), goal = AIFindClosestCell(to, 0, OBJ_NULL);
   tAIPathCellID end = 0;
   const BOOL free = AIPathcast(from, start, to, &end, kAIOK_Walk, NULL);
   printf("[test] cast from cell %u to cell %u: %s, ended in %u\n", start, goal, free ? "free" : "blocked", end);
   PrintCell(start);
   if (end != start)
      PrintCell(end);
   if (goal != start && goal != end)
      PrintCell(goal);
}

static void Path(const char *arguments)
{
   mxs_vector from, to;
   from.z = to.z = 3.0f;
   if (sscanf(arguments, "%f %f %f %f", &from.x, &from.y, &to.x, &to.y) != 4)
      return;
   IAIPath *path = AIPathfind(from, 0, to, 0, kAIOK_Walk, NULL);
   if (!path)
   {
      printf("[test] no path\n");
      return;
   }
   cMxsVector end;
   path->GetFinalDestination(&end);
   printf("[test] path to %.2f %.2f %.2f\n", end.x, end.y, end.z);
   for (const cAIPathEdge *edge = path->GetCurEdge(); edge; edge = path->GetCurEdge())
   {
      cMxsVector center;
      edge->GetCenter(&center);
      printf("[test]    from cell %u over edge %u %u at %.2f %.2f\n", edge->cell, edge->vertexA, edge->vertexB, center.x, center.y);
      if (path->Advance(kAIOK_Walk) != S_OK)
         break;
   }
   path->Release();
}

static struct
{
   int step, left;
   tSimTime next;
   unsigned seed;
   int hnd[4], at;               // the last four, 0 = none
} g_noise;

static void Noise(void)
{
   static const char *names[] = {"windlit1", "windlit2", "sg3a0wh1", "sg3a0wh2", "sg3a0wh3", "bird1", "bird2", "bird3"};
   const tSimTime now = GetSimTime();
   if (g_noise.left <= 0 || now < g_noise.next)
      return;
   g_noise.next = now + g_noise.step;
   g_noise.left--;
   g_noise.seed = g_noise.seed * 1103515245u + 12345u;
   int *hnd = &g_noise.hnd[g_noise.at++ & 3];
   if (*hnd)
      SFX_Kill_Hnd(*hnd - 1);
   *hnd = SFX_Play_Raw(1, NULL, names[(g_noise.seed >> 16) & 7]) + 1;
}

// The player's eyes are above its middle.
static void TurnHead(mxs_angvec facing)          // relative to the body
{
   PosPropLock++;
   PhysicsListenerLock = TRUE;
   PhysSetSubModRotation(PlayerObject(), PLAYER_HEAD, &facing);
   PhysicsListenerLock = FALSE;
   PosPropLock--;
}

// The body turns to the heading and the head to the pitch.
static void Look(ObjID player, mxs_vector place, float heading, float pitch)
{
   mxs_angvec facing;
   Turn(&facing, heading, 0.0f);
   ObjPosUpdate(player, &place, &facing);
   Turn(&facing, 0.0f, pitch);
   TurnHead(facing);
}

static void Face(ObjID obj, float left, float up)
{
   float heading, pitch, is_left, is_up, dist;
   mxs_vector eye;
   mxs_angvec view, facing;

   CameraGetLocation(PlayerCamera(), &eye, &view);
   PhysGetSubModRotation(PlayerObject(), PLAYER_HEAD, &facing);     // relative to the body
   if (BowAimPlace(obj, &is_left, &is_up, &dist))
   {
      facing.ty = (mxs_ang)(int)((short)view.ty - (up - is_up) / UNIT_DEGREES);
      facing.tz = (mxs_ang)(int)(facing.tz + (left - is_left) / UNIT_DEGREES);
      TurnHead(facing);
      return;
   }
   Direction(obj, &heading, &pitch);
   Look(PlayerObject(), ObjPosGet(PlayerObject())->loc.vec, heading + left, -(pitch + up));
}

static void PutEyes(ObjID player, const mxs_vector &eyes, float heading, float pitch)
{
   mxs_vector place = eyes, still;
   place.z -= 2.5f;
   mx_zero_vec(&still);
   Look(player, place, heading, pitch);
   PhysSetVelocity(player, &still);
}

enum { kThrough = 7 }; // behind the engine's types of models

static ObjID g_visited;

static void Visit(ObjID player, int number, int kind)
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   static ObjID objects[4096];
   int count = 0;
   for (ObjID obj = 1; obj < 4096; obj++)
   {
      int model;
      float alpha = 1.0f;
      if (obj == player || !pObjSys->Exists(obj) || !ObjPosGet(obj) || !ObjGetModelNumber(obj, &model) ||
          !ObjHasRefs(obj))
         continue;
      const int modelType = objmodelGetModelType(model);
      if (kind == kThrough ? (modelType != OM_TYPE_MD && modelType != OM_TYPE_MESH) ||
             !gAlphaRenderProp->Get(obj, &alpha) || alpha >= 1.0f || alpha <= 0.0f : modelType != kind)
         continue;
      const eRenderType type = ObjRenderType(obj);
      Location place = ObjPosGet(obj)->loc;
      if ((type == kRenderNormally || type == kRenderUnlit) && ComputeCellForLocation(&place) != CELL_INVALID)
         objects[count++] = obj;
   }
   if (!count)
      return;
   const ObjID obj = g_visited = objects[number % count];
   int model;
   ObjGetModelNumber(obj, &model);
   const void *data = objmodelGetModel(model);
   const int shape = objmodelGetModelType(model);
   const float radius = shape == OM_TYPE_MD ? ((const mds_model *)data)->radius : 3.0f;
   Location middle = ObjPosGet(obj)->loc, eyes, hit;
   if (shape == OM_TYPE_MESH)
      middle.vec.z += 1.0f;
   // The first place around it from which it can be seen.
   for (int i = 0; i < 64; i++)
   {
      const float angle = (number + i * 5) % 16 * (float)MX_REAL_PI / 8, up = 0.35f - i / 16 * 0.3f;
      const float far = (radius < 1.0f ? 2.5f : radius * 2.0f) * (1.0f - i / 16 * 0.15f);
      mxs_vector place;
      mx_mk_vec(&place, middle.vec.x + far * cosf(angle), middle.vec.y + far * sinf(angle), middle.vec.z + far * up);
      MakeLocationFromVector(&eyes, &place);
      if (ComputeCellForLocation(&eyes) == CELL_INVALID)
         continue;
      eyes.cell = ComputeCellForLocation(&eyes);
      middle.cell = CELL_INVALID;
      if (i < 63 && !PortalRaycast(&eyes, &middle, &hit, 0) && PortalRaycastTime * far < far - radius - 0.3f)
         continue;
      PutEyes(player, place, atan2f(-sinf(angle), -cosf(angle)) * 180 / (float)MX_REAL_PI,
              atanf(up) * 180 / (float)MX_REAL_PI);
      const char *name = objmodelGetName(model);
      printf("[test] object %d of %d: %d, model %s, from %.1f %.1f %.1f\n", number % count, count, obj,
             name ? name : "", place.x, place.y, place.z);
      return;
   }
   printf("[test] no place to see object %d from\n", obj);
}

static void ListParticles()
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   static const char *const types[] = {"pixels", "colored pixels", "squares", "colored squares", "disks", "bitmap"};
   for (ObjID obj = 1; obj < 4096; obj++)
   {
      if (!pObjSys->Exists(obj))
         continue;
      const ParticleGroup *pg = ObjGetParticleGroup(obj);
      if (!pg)
         continue;
      const ObjPos *pos = ObjPosGet(obj);
      const mxs_vector place = pos ? pos->loc.vec : mxs_vector();
      const ParticleLaunchInfo *launch = ObjGetParticleGroupLaunchInfo(obj);
      const int type = pg->render_type;
      printf("[particles] %d at %.0f %.0f %.0f: %d %s of %.2f, colors %d %d %d, alpha %d, fade %.1f of %.1f s, "
             "motion %d, animation %d%s%s%s%s%s %s\n", obj, place.x, place.y, place.z, pg->n,
         type >= 0 && type < 6 ? types[type] : "?", pg->size, pg->cr, pg->cg, pg->cb, pg->ca, fix_float(pg->fade_time),
         launch ? fix_float(launch->time_range[0]) : 0.0f, pg->motion_type, pg->anim_type,
         pg->active ? "" : ", off", pg->worldspace ? ", world" : "", pg->spin_group ? ", spin" : "",
         pg->shared_list ? ", shared" : "", pg->tiny_dropout ? ", dropout" : "", type == 5 ? pg->modelname : "");
   }
}

static int HangForever(const void *, const void *)
{
   for (volatile int i = 0;; ++i)
      PlayerObject();
}

// FALSE: not a command of this file
EXTERN BOOL Ps3TestCommand(const char *name, const char *arguments)
{
   const ObjID player = PlayerObject();
   float x, y, z, heading = 0.0f, pitch = 0.0f;

   if (!strcmp(name, "go"))
   {
      const int n = sscanf(arguments, "%f %f %f %f", &x, &y, &z, &heading);
      const ObjPos *pos = player != OBJ_NULL ? ObjPosGet(player) : NULL;
      if (n < 3 || !pos)
         return TRUE;
      mxs_vector place, still;
      mxs_angvec facing = pos->fac;
      mx_mk_vec(&place, x, y, z);
      mx_zero_vec(&still);
      if (n > 3)
         Turn(&facing, heading, 0.0f);
      ObjPosUpdate(player, &place, &facing);
      PhysSetVelocity(player, &still);
      Print(player);
   }
   else if (!strcmp(name, "cell"))
   {
      int cell;
      if (sscanf(arguments, "%d %f %f", &cell, &heading, &pitch) < 1 || player == OBJ_NULL || cell < 0)
         return TRUE;
      PutEyes(player, WR_CELL(cell % wr_num_cells)->sphere_center, heading, pitch);
   }
   else if (!strcmp(name, "mouse"))
   {
      int left, top;
      if (sscanf(arguments, "%d %d", &left, &top) == 2)
         mouse_put_xy((short)left, (short)top);
   }
   else if (!strcmp(name, "god"))
      g_god = atoi(arguments) != 0;
   else if (!strcmp(name, "stand"))
   {
      unsigned number;
      if (sscanf(arguments, "%u %f %f", &number, &heading, &pitch) < 1 || player == OBJ_NULL || !g_AIPathDB.m_nCells)
         return TRUE;
      mxs_vector place = g_AIPathDB.GetCenter(1 + number % g_AIPathDB.m_nCells);
      place.z += 6.0f;
      PutEyes(player, place, heading, pitch);
   }
   else if (!strcmp(name, "visit"))
   {
      int number, kind = OM_TYPE_MD;
      if (sscanf(arguments, "%d %d", &number, &kind) >= 1 && player != OBJ_NULL && number >= 0)
         Visit(player, number, kind);
   }
   else if (!strcmp(name, "look"))
   {
      const ObjPos *pos = player != OBJ_NULL ? ObjPosGet(player) : NULL;
      if (sscanf(arguments, "%f %f", &heading, &pitch) < 1 || !pos)
         return TRUE;
      Look(player, pos->loc.vec, heading, pitch);
      Print(player);
   }
   else if (!strcmp(name, "face"))
   {
      int obj;
      float left = 0.0f, up = 0.0f;
      AutoAppIPtr_(ObjectSystem, pObjSys);
      if (sscanf(arguments, "%d %f %f", &obj, &left, &up) < 1)
         return TRUE;
      if (!obj)
         obj = g_visited;
      if (pObjSys->Exists(obj) && ObjPosGet(obj) && PhysObjHasPhysics(player))
         Face(obj, left, up);
   }
   else if (!strcmp(name, "take"))
   {
      char *end;
      for (const char *at = arguments; ; at = end)
      {
         const ObjID obj = strtol(at, &end, 10);
         if (end == at)
            break;
         AutoAppIPtr(Inventory);
         const HRESULT added = pInventory->Add(obj), chosen = pInventory->Select(obj);
         printf("[test] took %d: %x, selected: %x\n", obj, (unsigned)added, (unsigned)chosen);
      }
   }
   else if (!strcmp(name, "give"))
      Give(arguments, player);
   else if (!strcmp(name, "objects"))
      MakeObjects(arguments, player);
   else if (!strcmp(name, "where"))
   {
      char *end;
      for (const char *at = arguments; ; at = end)
      {
         const ObjID obj = strtol(at, &end, 10);
         if (end == at)
            break;
         Print(obj ? obj : player);
         PrintModel(obj ? obj : player);
      }
   }
   else if (!strcmp(name, "joints"))
      PrintJoints(atoi(arguments));
   else if (!strcmp(name, "near"))
   {
      float feet = 20.0f;
      sscanf(arguments, "%f", &feet);
      const ObjPos *here = player != OBJ_NULL ? ObjPosGet(player) : NULL;
      AutoAppIPtr_(ObjectSystem, pObjSys);
      AutoAppIPtr_(TraitManager, pTraitMan);
      for (ObjID obj = 1; here && obj < 4096; obj++)
      {
         const ObjPos *pos = pObjSys->Exists(obj) && PhysObjHasPhysics(obj) ? ObjPosGet(obj) : NULL;
         if (!pos || mx_dist2_vec(&pos->loc.vec, &here->loc.vec) > feet * feet)
            continue;
         const char *kind = pObjSys->GetName(pTraitMan->GetArchetype(obj));
         printf("[test] near: %d (%s) at %.1f %.1f %.1f\n", obj, kind ? kind : "", pos->loc.vec.x,
                pos->loc.vec.y, pos->loc.vec.z);
      }
   }
   else if (!strcmp(name, "follow"))
   {
      int obj = 0;
      g_follow.step = 500;
      g_follow.left = 20;
      sscanf(arguments, "%d %d %d", &obj, &g_follow.step, &g_follow.left);
      g_follow.obj = obj ? obj : player;
      g_follow.next = 0;
   }
   else if (!strcmp(name, "clock"))
   {
      // The simulation takes steps of at least some milliseconds, whatever the clock says.
      const BOOL stop = atoi(arguments) == 0;
      SetSimTimeScale(stop ? 1e-6f : 1.0f);
      Ps3StopClock(stop);
   }
   else if (!strcmp(name, "env"))
   {
      char variable[64], value[64] = "";
      const int n = sscanf(arguments, "%63s %63s", variable, value);
      if (n == 2)
         setenv(variable, value, 1);
      else if (n == 1)
         unsetenv(variable);
   }
   else if (!strcmp(name, "osm"))
   {
      if (*arguments)
         osm32::cCore::m_mode = atoi(arguments);
      const osm32::cCore::sStatistics &counts = osm32::cCore::m_statistics;
      Ps3Log("[osm] mode %d: %u instructions decoded to %u operations, %u left to the other interpreter, %u compared, %u different\n",
         osm32::cCore::m_mode, (unsigned)counts.instructions, (unsigned)counts.operations, (unsigned)counts.steps,
         (unsigned)counts.checked, (unsigned)counts.different);
      int objects, scripts, notBegun;
      Ps3CountScripts(&objects, &scripts, &notBegun);
      Ps3Log("[osm] %d objects with %d scripts, %d of them without BeginScript\n", objects, scripts, notBegun);
   }
   else if (!strcmp(name, "paths"))
   {
      int number;
      if (!strncmp(arguments, "test", 4))
         Ps3PathsTest(atoi(arguments + 4));
      else if (sscanf(arguments, "%d", &number) == 1)
         g_ps3Paths = number;
      Ps3PathsPrint();
   }
   else if (!strcmp(name, "rooms"))
   {
      int number;
      if (!strncmp(arguments, "test", 4))
         Ps3RoomsTest(atoi(arguments + 4) > 0 ? atoi(arguments + 4) : 200);
      else if (sscanf(arguments, "%d", &number) == 1)
         g_ps3Rooms = number;
   }
   else if (!strcmp(name, "donors"))
      Ps3DonorsCompare(atoi(arguments) > 0 ? atoi(arguments) : 1);
   else if (!strcmp(name, "own"))
      Ps3OwnCheck();
   else if (!strcmp(name, "osmtrace"))
      osm32::g_osmTrace = atoi(arguments) != 0;
   else if (!strcmp(name, "cast"))
      Cast(arguments);
   else if (!strcmp(name, "path"))
      Path(arguments);
   else if (!strcmp(name, "walk"))
   {
      int ai;
      float x2, y2;
      AutoAppIPtr_(ObjectSystem, pObjSys);
      if (sscanf(arguments, "%d %f %f %f %f", &ai, &x, &y, &x2, &y2) != 5 || !pObjSys->Exists(ai) ||
          !ObjPosGet(ai))
         return TRUE;
      z = ObjPosGet(ai)->loc.vec.z;
      g_walk.ai = ai;
      g_walk.goal[0] = Marker(x, y, z);
      g_walk.goal[1] = Marker(x2, y2, z);
      g_walk.to = 0;
      Walk();
   }
   else if (!strcmp(name, "send"))
   {
      int obj;
      char message[64];
      if (sscanf(arguments, "%d %63s", &obj, message) != 2)
         return TRUE;
      sScrMsg *msg = new sScrMsg(obj, message);
      AutoAppIPtr(ScriptMan);
      if (pScriptMan)
         pScriptMan->SendMessage(msg);
      SafeRelease(msg);
      printf("[test] sent %s to %d\n", message, obj);
   }
   else if (!strcmp(name, "particles"))
      ListParticles();
   else if (!strcmp(name, "crash"))
   {
      printf("[test] an access to memory that does not exist follows\n");
      static volatile int *volatile nowhere = (volatile int *)16;
      *nowhere = 1;
   }
   else if (!strcmp(name, "hang"))
   {
      // Through a pointer, as the engine's calls often are.
      printf("[test] an endless loop follows\n");
      static int (*const volatile compare)(const void *, const void *) = HangForever;
      int numbers[2] = {2, 1};
      qsort(numbers, 2, sizeof(numbers[0]), compare);
   }
   else if (!strcmp(name, "noise"))
   {
      g_noise.next = 0;
      sscanf(arguments, "%d %d", &g_noise.step, &g_noise.left);
   }
   else
      return FALSE;
   return TRUE;
}

// Once per frame.
EXTERN void Ps3TestFrame(void)
{
   int most, points;
   Noise();
   if (g_god && PlayerObjectExists() && ObjGetMaxHitPoints(PlayerObject(), &most) &&
       ObjGetHitPoints(PlayerObject(), &points) && points < most)
      ObjSetHitPoints(PlayerObject(), most);
   if (g_walk.ai != OBJ_NULL && g_walk.goal[1] != OBJ_NULL)
   {
      AutoAppIPtr_(ObjectSystem, pObjSys);
      const ObjID goal = g_walk.goal[g_walk.to];
      if (!pObjSys->Exists(g_walk.ai) || !pObjSys->Exists(goal))
         g_walk.ai = OBJ_NULL;
      else
      {
         const mxs_vector &at = ObjPosGet(g_walk.ai)->loc.vec, &there = ObjPosGet(goal)->loc.vec;
         const float x = there.x - at.x, y = there.y - at.y;
         const tSimTime now = GetSimTime();
         if (x * x + y * y < 9.0f)
         {
            g_walk.to ^= 1;
            Walk();
         }
         if (now - g_walk.when > 2000)
         {
            if (mx_dist2_vec(&at, &g_walk.last) < 0.01f)      // stands still: say it again
               Walk();
            g_walk.last = at;
            g_walk.when = now;
         }
      }
   }
   if (g_follow.left <= 0)
      return;
   const tSimTime now = GetSimTime();
   if (now < g_follow.next)
      return;
   g_follow.next = now + g_follow.step;
   g_follow.left--;
   Print(g_follow.obj);
}
