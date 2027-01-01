// Aim assist for the bow with a controller, engine side: finds the creatures in
// view, turns the view (headmove.c asks once per frame) and the arrow at the
// shot (drkwbow.cpp). The arithmetic is in bowaim.h.
//
// Only creatures count, that is what has a skeleton and an AI and is not dead:
// no practice boards, dummies, cameras or torches. Arrows at anything else fly
// as the bow points.
//
// "bow_aim_assist" in the config sets how much it helps (0 = none, 1 =
// default, 2 = most), "bow_aim_speed" how fast the stick turns the view while
// the bow is up (1 = default).

#include <math.h>
#include <stdio.h>

#include <lg.h>
#include <comtools.h>
#include <appagg.h>
#include <config.h>
#include <matrix.h>

#include <objtype.h>
#include <iobjsys.h>
#include <traitman.h>
#include <traitbas.h>
#include <objpos.h>
#include <osysbase.h>

#include <camera.h>
#include <playrobj.h>
#include <simtime.h>
#include <gen_bind.h>

#include <wrtype.h>
#include <port.h>

#include <phcore.h>
#include <phmods.h>
#include <phmod.h>
#include <phmodsph.h>
#include <physapi.h>
#include <phprop.h>
#include <phoprop.h>
#include <phconst.h>

#include <ai.h>
#include <aiapiiai.h>
#include <aisgtcst.h>

#include <creatext.h>
#include <crjoint.h>
#include <rendprop.h>

#include <drkinvui.h>
#include <drkwbow.h>

#include "bowaim.h"

// Must be last header
#include <dbmem.h>

///////////////////////////////////////////////////////////////////////////////

enum                       // the creatures an arrow is meant for
{
   kAimAlive  = 1,         // all
   kAimFire   = 2,         // those of fire
   kAimUndead = 4,
};

#define AIM_BODIES    8    // looked at every frame
#define AIM_LOOK_MS   100  // how often they are chosen anew
#define AIM_SEE_MS    150  // how long a sight test holds
#define AIM_LOST_MS   400  // out of sight for longer: lost
#define AIM_CONE      0.90f   // cosine of the angle in which they are chosen
#define AIM_FAR       130.0f  // feet

struct sAimInfo            // to g_body of the same index
{
   float    last[3];       // its chest in the last frame
   BOOL     known;
   tSimTime when;          // of the sight test, 0 = none yet
   tSimTime seen;          // when it was in sight, 0 = not yet
};

static sAimBody  g_body[AIM_BODIES];
static sAimInfo  g_info[AIM_BODIES];
static int       g_bodies = 0;
static tSimTime  g_chosen = 0;         // when

static ObjID     g_kindOf = OBJ_NULL;  // arrow archetype g_kind is for
static tSimTime  g_kindAt = 0;         // when it was looked up
static int       g_kind = 0;
static float     g_speed = 60.0f;      // of that arrow at full power
static float     g_gravity = 21.0f;

static sAimState g_state;
static sAimTune  g_tune = { 1.0f, 1.0f };
static BOOL      g_tuneRead = FALSE;
static BOOL      g_aiming = FALSE;
static float     g_step = 1.0f / 60.0f;   // length of the last frame

///////////////////////////////////////////////////////////////////////////////

EXTERN void BowAimSet(float strength, float speed)
{
   g_tune.strength = AimClamp(strength, 0.0f, 2.0f);
   g_tune.speed = AimClamp(speed, 0.3f, 3.0f);
   g_tuneRead = TRUE;
}

static void ReadTune(void)
{
   float strength = 1.0f, speed = 1.0f;

   config_get_float("bow_aim_assist", &strength);
   config_get_float("bow_aim_speed", &speed);
   BowAimSet(strength, speed);
}

static ObjID Named(const char *name)
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   return pObjSys->GetObjectNamed(name);
}

static BOOL IsA(ObjID obj, const char *name)
{
   const ObjID arch = Named(name);
   if (arch == OBJ_NULL)
      return FALSE;
   AutoAppIPtr_(TraitManager, pTraitMan);
   return obj == arch || pTraitMan->ObjHasDonor(obj, arch);
}

// The gravity on the arrow once it flies. On the bow it has no physics yet, and
// this property is not inherited: the launch copies it from the archetype that
// holds it (some way up, "Projectile" for most arrows).
static float ArrowGravity(ObjID arrow)
{
   AutoAppIPtr_(TraitManager, pTraitMan);
   cPhysAttrProp *attr;
   ObjID obj = arrow;

   for (int n = 0; obj != OBJ_NULL && n < 16; n++)
   {
      if (g_pPhysAttrProp->Get(obj, &attr))
         return kGravityAmt * attr->gravity * 0.01f;
      obj = pTraitMan->GetArchetype(obj);
   }
   return kGravityAmt;
}

// Looks up what the arrow on the bow is for and how it flies.
static void ReadArrow(ObjID arrow)
{
   mxs_vector *vel;

   g_speed = 0.0f;
   if (g_pPhysInitVelProp->Get(arrow, &vel))
      g_speed = mx_mag_vec(vel);
   g_gravity = ArrowGravity(arrow);

   g_kind = kAimAlive;
   if (IsA(arrow, "water"))
      g_kind = kAimFire | (IsA(arrow, "HolyH2OArrow") ? kAimUndead : 0);
   else if (IsA(arrow, "noise") || IsA(arrow, "EarthArrow") || IsA(arrow, "RopeArrow"))
      g_kind = 0;
}

///////////////////////////////////////////////////////////////////////////////

static inline void Copy(float *dst, const mxs_vector *src)
{
   dst[0] = src->x;
   dst[1] = src->y;
   dst[2] = src->z;
}

static void ReadView(sAimView *w)
{
   Camera *cam = PlayerCamera();
   mxs_vector pos;
   mxs_angvec ang;
   mxs_matrix mat;

   CameraGetLocation(cam, &pos, &ang);
   mx_ang2mat(&mat, &ang);
   Copy(w->eye, &pos);
   Copy(w->f, &mat.vec[0]);
   Copy(w->l, &mat.vec[1]);
   Copy(w->u, &mat.vec[2]);
   w->zoom = cam->zoom;
   AimSight(w);
}

// The arrow as it would leave now.
static void ReadShot(const sAimView *w, float power, sAimArrow *q)
{
   const ObjID arrow = BowArrow();
   const ObjPos *pos = arrow != OBJ_NULL ? ObjPosGet(arrow) : NULL;

   for (int i = 0; i < 3; i++)
      q->s[i] = w->eye[i];
   if (pos)
   {
      float s[3], d[3];
      Copy(s, &pos->loc.vec);
      for (int i = 0; i < 3; i++)
         d[i] = s[i] - w->eye[i];
      if (AimDot(d, d) < 25.0f)
         for (int i = 0; i < 3; i++)
            q->s[i] = s[i];
   }
   mxs_vector vel;
   mx_zero_vec(&vel);
   if (PhysObjHasPhysics(PlayerObject()))
      PhysGetVelocity(PlayerObject(), &vel);
   Copy(q->w, &vel);
   q->speed = g_speed * power;
   q->g = g_gravity;
   q->step = g_step;
}

static BOOL Joint(ObjID obj, int joint, float *place)
{
   if (GetCreatureJointID(obj, joint) < 0)
      return FALSE;
   Copy(place, &GetCreatureJointPos(obj, joint));
   return TRUE;
}

// Where the creature is now: what one sees of it, what an arrow can hit and the
// middle of its chest.
static BOOL ReadBody(ObjID obj, sAimBody *b)
{
   const ObjPos *pos = ObjPosGet(obj);
   if (!pos || !CreatureExists(obj))
      return FALSE;
   b->id = obj;

   // An arrow hits the spheres of its physics: for most kinds one around the
   // hips and one around the chest, else a single one.
   cPhysModel *model = g_PhysModels.Get(obj);
   float low[3], high[3], n[3], r0 = 0.8f, r1;
   Copy(low, &pos->loc.vec);
   Copy(high, &pos->loc.vec);
   BOOL two = FALSE;
   if (model && (model->GetType(0) == kPMT_Sphere || model->GetType(0) == kPMT_SphereHat))
   {
      const cPhysSphereModel *ball = (const cPhysSphereModel *)model;
      Copy(low, &model->GetLocationVec(0));
      Copy(high, &model->GetLocationVec(0));
      r0 = r1 = ball->GetRadius(0);
      if (model->NumSubModels() > 1 && model->GetType(1) == kPMT_Sphere && ball->GetRadius(1) > 0.1f)
      {
         Copy(high, &model->GetLocationVec(1));
         r1 = ball->GetRadius(1);
         two = TRUE;
      }
   }
   else
      r1 = r0;
   for (int i = 0; i < 3; i++)
      n[i] = high[i] - low[i];
   if (AimUnit(n) < 0.1f)
   {
      n[0] = n[1] = 0.0f;
      n[2] = 1.0f;
   }
   // some way into the spheres; a single one is often larger than the creature
   const float reach = two ? 0.6f : 0.3f;
   for (int i = 0; i < 3; i++)
   {
      b->lo[i] = low[i] - n[i] * r0 * reach;
      b->hi[i] = high[i] + n[i] * r1 * reach;
   }

   // what one sees: from the feet, if it has any, to the upper sphere
   b->r = AimClamp(0.5f * (r0 + r1), 0.4f, 2.5f);
   float left[3], right[3];
   for (int i = 0; i < 3; i++)
   {
      b->a[i] = low[i];
      b->b[i] = high[i];
   }
   if (two && Joint(obj, kCJ_LAnkle, left) && Joint(obj, kCJ_RAnkle, right))
   {
      const float feet = 0.5f * (left[2] + right[2]) - 0.3f + b->r;
      if (feet < low[2] && feet > low[2] - 10.0f)
      {
         for (int i = 0; i < 2; i++)
            b->a[i] = 0.5f * (left[i] + right[i]);
         b->a[2] = feet;
      }
   }

   // the middle of the chest: half way from the neck to the belly
   if (!two || !Joint(obj, kCJ_Neck, left) || !Joint(obj, kCJ_Abdomen, right))
      for (int i = 0; i < 3; i++)
      {
         left[i] = low[i];
         right[i] = high[i];
      }
   for (int i = 0; i < 3; i++)
      b->chest[i] = 0.5f * (left[i] + right[i]);
   return TRUE;
}

struct sPicked
{
   ObjID obj;
   float worth;            // smaller = nearer to the middle of the view
};

// Is it a creature before the camera, in reach and right for this arrow? Keeps
// the best AIM_BODIES, the best first.
static void Offer(const sAimView *w, ObjID obj, sPicked *list, int *n)
{
   if (!ObjHasRefs(obj) || !CreatureExists(obj))
      return;
   const ObjPos *pos = ObjPosGet(obj);
   if (!pos)
      return;
   float d[3];
   Copy(d, &pos->loc.vec);
   for (int i = 0; i < 3; i++)
      d[i] -= w->eye[i];
   const float dist2 = AimDot(d, d);
   if (dist2 > AIM_FAR * AIM_FAR || dist2 < 1.0f)
      return;
   const float ahead = AimDot(d, w->f);
   const float dist = sqrtf(dist2);
   // close ones may stand far off the middle of the view
   if (ahead < (dist < 12.0f ? 0.6f : AIM_CONE) * dist)
      return;
   const float worth = dist - ahead + 0.002f * dist;
   if (*n == AIM_BODIES && list[AIM_BODIES - 1].worth <= worth)
      return;

   // these cost more, so they come last
   if (!(g_kind & kAimAlive) &&
       !((g_kind & kAimFire) && (IsA(obj, "FireElement") || IsA(obj, "FireShadow"))) &&
       !((g_kind & kAimUndead) && (IsA(obj, "Undead") || IsA(obj, "ZombieTypes"))))
      return;

   if (*n < AIM_BODIES)
      (*n)++;
   int at = *n - 1;
   for (; at > 0 && list[at - 1].worth > worth; at--)
      list[at] = list[at - 1];
   list[at].obj = obj;
   list[at].worth = worth;
}

static void Choose(const sAimView *w)
{
   sPicked list[AIM_BODIES];
   int n = 0;

   AutoAppIPtr_(AIManager, pAIMan);
   tAIIter iter;
   for (IAI *ai = pAIMan->GetFirst(&iter); ai; ai = pAIMan->GetNext(&iter))
   {
      const cAIState *state = ((cAI *)ai)->GetState();
      if (state && !state->IsDead())
         Offer(w, state->GetID(), list, &n);
      ai->Release();
   }
   pAIMan->GetDone(&iter);

   // keep what is known about those that stay
   sAimBody body[AIM_BODIES];
   sAimInfo info[AIM_BODIES];
   int m = 0;
   for (int i = 0; i < n; i++)
   {
      if (!ReadBody(list[i].obj, &body[m]))
         continue;
      for (int j = 0; j < 3; j++)
      {
         body[m].v[j] = 0.0f;
         body[m].c[j] = body[m].chest[j];
      }
      info[m].known = FALSE;
      info[m].when = info[m].seen = 0;
      for (int k = 0; k < g_bodies; k++)
         if (g_body[k].id == body[m].id)
         {
            info[m] = g_info[k];
            for (int j = 0; j < 3; j++)
            {
               body[m].v[j] = g_body[k].v[j];
               body[m].c[j] = g_body[k].c[j];
            }
         }
      m++;
   }
   for (int i = 0; i < m; i++)
   {
      g_body[i] = body[i];
      g_info[i] = info[i];
   }
   g_bodies = m;
}

// Their places in this frame, and their speed from the way since the last.
static void Track(void)
{
   AutoAppIPtr_(ObjectSystem, pObjSys);
   int m = 0;

   for (int i = 0; i < g_bodies; i++)
   {
      sAimBody b = g_body[i];
      sAimInfo o = g_info[i];
      if (!pObjSys->Exists(b.id) || !ReadBody(b.id, &b))
         continue;
      AimTrack(&b, o.last, !o.known, g_step);
      o.known = TRUE;
      g_body[m] = b;
      g_info[m] = o;
      m++;
   }
   g_bodies = m;
}

// Does nothing of the level stand before this place?
static BOOL InSight(const float *eye, const float *place, float r)
{
   float d[3];
   mxs_vector start, end;
   Location from, to;

   for (int i = 0; i < 3; i++)
      d[i] = place[i] - eye[i];
   const float part = AimClamp(1.0f - (r + 0.3f) / sqrtf(AimDot(d, d)), 0.1f, 1.0f);
   mx_mk_vec(&start, eye[0], eye[1], eye[2]);
   mx_mk_vec(&end, eye[0] + d[0] * part, eye[1] + d[1] * part, eye[2] + d[2] * part);
   MakeLocationFromVector(&from, &start);
   MakeLocationFromVector(&to, &end);
   return CellFromLoc(&from) != CELL_INVALID && AISightCast(&from, &to);
}

// Is its chest or its head in sight, or was it a moment ago?
static int See(int index, const sAimFit *fit, void *data)
{
   const sAimView *w = (const sAimView *)data;
   const sAimBody *b = &g_body[index];
   sAimInfo *o = &g_info[index];
   const tSimTime now = GetSimTime() ? GetSimTime() : 1;

   if (!o->when || now - o->when >= AIM_SEE_MS)
   {
      if (InSight(w->eye, b->chest, b->r) || InSight(w->eye, b->hi, 0.3f))
         o->seen = now;
      o->when = now;
   }
   return o->seen && now - o->seen < AIM_LOST_MS;
}

// Does the arc reach the body without touching a wall?
static BOOL ArcIsFree(const sAimArrow *q, const sAimFit *fit, float r)
{
   const float end = fit->t - (r + 0.5f) / q->speed;
   mxs_vector p;
   Location from, to, hit;

   if (end <= 0.0f)
      return TRUE;
   mx_mk_vec(&p, q->s[0], q->s[1], q->s[2]);
   MakeLocationFromVector(&from, &p);
   if (CellFromLoc(&from) == CELL_INVALID)
      return TRUE;
   for (int k = 1; k <= 8; k++)
   {
      const float t = end * k / 8.0f;
      mx_mk_vec(&p, q->s[0] + (fit->dir[0] * q->speed + q->w[0]) * t,
                q->s[1] + (fit->dir[1] * q->speed + q->w[1]) * t,
                q->s[2] + (fit->dir[2] * q->speed + q->w[2]) * t
                   - 0.5f * q->g * t * (t + q->step));
      MakeLocationFromVector(&to, &p);
      if (!PortalRaycast(&from, &to, &hit, FALSE))
         return FALSE;
      from = to;
      if (CellFromLoc(&from) == CELL_INVALID)
         return FALSE;
   }
   return TRUE;
}

///////////////////////////////////////////////////////////////////////////////
//
// The last arrow that was released at a body, on its way there.
//

static struct
{
   ObjID    arrow;         // OBJ_NULL = none
   ObjID    body;
   float    k;             // the point of its middle that is meant, from lo to hi
   float    left;          // the turn the arrow may still take
   float    gravity;
   tSimTime until;
   sAimBody now;           // the body, followed from frame to frame
   float    last[3];
} g_guide;

static void GuideStart(ObjID arrow, const sAimBody *b, const float *last, const sAimArrow *q,
                       const sAimFit *fit, float part)
{
   g_guide.arrow = arrow;
   g_guide.body = b->id;
   g_guide.k = fit->k;
   g_guide.left = AIM_GUIDE_MOST * AIM_DEG * part;
   g_guide.gravity = q->g;
   g_guide.until = GetSimTime() + (tSimTime)(1000.0f * fit->t) + 200;
   g_guide.now = *b;
   for (int i = 0; i < 3; i++)
      g_guide.last[i] = last[i];
}

static void GuideFlight(void)
{
   if (g_guide.arrow == OBJ_NULL)
      return;

   AutoAppIPtr_(ObjectSystem, pObjSys);
   const ObjPos *pos;
   mxs_vector vel;
   if (GetSimTime() > g_guide.until || !pObjSys->Exists(g_guide.arrow) ||
       !pObjSys->Exists(g_guide.body) || !PhysObjHasPhysics(g_guide.arrow) ||
       !(pos = ObjPosGet(g_guide.arrow)) || !ReadBody(g_guide.body, &g_guide.now))
   {
      g_guide.arrow = OBJ_NULL;
      return;
   }
   AimTrack(&g_guide.now, g_guide.last, FALSE, g_step);

   sAimArrow q;
   float p[3], dir[3];
   PhysGetVelocity(g_guide.arrow, &vel);
   Copy(q.s, &pos->loc.vec);
   Copy(dir, &vel);
   q.speed = sqrtf(AimDot(dir, dir));
   if (q.speed < 10.0f)          // it hit something
   {
      g_guide.arrow = OBJ_NULL;
      return;
   }
   q.g = g_guide.gravity;
   q.step = g_step;
   for (int i = 0; i < 3; i++)
   {
      q.w[i] = 0.0f;
      dir[i] /= q.speed;
      p[i] = g_guide.now.lo[i] + (g_guide.now.hi[i] - g_guide.now.lo[i]) * g_guide.k;
   }
   AimGuide(&q, p, g_guide.now.v, &g_tune, g_step, dir, &g_guide.left);
   mx_mk_vec(&vel, dir[0] * q.speed, dir[1] * q.speed, dir[2] * q.speed);
   PhysSetVelocity(g_guide.arrow, &vel);
}

///////////////////////////////////////////////////////////////////////////////
//
// Flight check of builds with messages: follows a released arrow and logs where
// its way passes the point it was meant for, seen from the archer.
//

#ifdef WARN_ON

static struct
{
   ObjID     arrow;        // OBJ_NULL = nothing to follow
   ObjID     body;
   float     t;            // when it should be there
   tSimTime  from;
   float     last[3];
   BOOL      known;        // the values below were set
   float     k;            // the point: where between lo and hi of the body
   float     right, up;    // where its way passes this point
   float     chest;        // how far the point is above the middle of the chest
   float     left;         // the way that was left then, along the flight
   float     at;           // seconds after the shot
} g_flight;

static void WatchStart(ObjID arrow, ObjID body, const sAimArrow *q, const sAimFit *fit)
{
   g_flight.arrow = arrow;
   g_flight.body = body;
   for (int i = 0; i < 3; i++)
      g_flight.last[i] = q->s[i];
   g_flight.t = fit->t;
   g_flight.k = fit->k;
   g_flight.from = GetSimTime();
   g_flight.known = FALSE;
}

static void WatchFlight(void)
{
   if (g_flight.arrow == OBJ_NULL)
      return;

   AutoAppIPtr_(ObjectSystem, pObjSys);
   const float t = (GetSimTime() - g_flight.from) * 0.001f;
   const ObjPos *pos = pObjSys->Exists(g_flight.arrow) ? ObjPosGet(g_flight.arrow) : NULL;
   BOOL done = !pos || !pObjSys->Exists(g_flight.body) || t > g_flight.t + 0.5f;

   if (!done && t > 0.0f)
   {
      float x[3], n[3], c[3], way = 0.0f;
      sAimBody b;
      Copy(x, &pos->loc.vec);
      for (int i = 0; i < 3; i++)
      {
         n[i] = x[i] - g_flight.last[i];
         way += n[i] * n[i];
      }
      way = sqrtf(way);
      if (way < 0.1f)
         done = t > 0.1f;        // it sticks in something
      else if (ReadBody(g_flight.body, &b))
      {
         float left = 0.0f;
         for (int i = 0; i < 3; i++)
         {
            n[i] /= way;
            c[i] = b.lo[i] + (b.hi[i] - b.lo[i]) * g_flight.k - x[i];
            left += c[i] * n[i];
            g_flight.last[i] = x[i];
         }
         if (left < -0.5f)
            done = TRUE;         // past it
         else
         {
            const float flat = sqrtf(n[0] * n[0] + n[1] * n[1]) + 1e-6f;
            g_flight.right = ((n[0] * left - c[0]) * n[1] - (n[1] * left - c[1]) * n[0]) / flat;
            g_flight.up = n[2] * left - c[2];
            g_flight.left = left;
            g_flight.at = t;
            g_flight.chest = c[2] + x[2] - b.chest[2];
            g_flight.known = TRUE;
         }
      }
   }
   if (done)
   {
      if (g_flight.known)
         printf("[aim] hit at %d: %.2f ft right, %.2f ft up of the point meant, which is %.2f ft up of "
                "its chest; last seen %.1f ft before it at %.2f s (%.2f s expected)\n",
                g_flight.body, g_flight.right, g_flight.up, g_flight.chest, g_flight.left, g_flight.at,
                g_flight.t);
      g_flight.arrow = OBJ_NULL;
   }
}
#endif

///////////////////////////////////////////////////////////////////////////////

struct sAimPlaceOf         // of the sight, seen from a creature's chest
{
   float left, up;         // degrees
   float dist;             // feet to the chest
};

static void PlaceOf(const sAimView *w, const sAimBody *b, sAimPlaceOf *at)
{
   float d[3];
   for (int i = 0; i < 3; i++)
      d[i] = b->chest[i] - w->eye[i];
   at->dist = AimUnit(d);
   AimWay(d, w->s, &at->left, &at->up);
   at->left /= AIM_DEG;
   at->up /= AIM_DEG;
}

#ifdef DARK_TEST_COMMANDS
// For ps3_test.cpp: how many degrees the sight is from the creature's chest.
EXTERN BOOL BowAimPlace(ObjID obj, float *left, float *up, float *dist)
{
   sAimView w;
   sAimBody b;
   sAimPlaceOf at;
   if (!ReadBody(obj, &b))
      return FALSE;
   ReadView(&w);
   PlaceOf(&w, &b, &at);
   *left = at.left;
   *up = at.up;
   *dist = at.dist;
   return TRUE;
}
#endif

// Called every frame with the stick's rates (turns per second; right and down
// are positive). TRUE: the view is to turn by yaw (left) and pitch (up), in
// turns, and by nothing else.
EXTERN BOOL BowAimLook(int ms, float turn, float look, float *yaw, float *pitch)
{
   float power;
   sAimView w;
   sAimFit fit;
   int best = -1;

   if (!g_tuneRead)
      ReadTune();
#ifdef WARN_ON
   WatchFlight();
#endif
   const float dt = AimClamp(ms * 0.001f, 0.001f, 0.1f);
   GuideFlight();
   const BOOL aiming = BowIsAiming(&power) && !InvUIRadialActive();

   if (aiming)
   {
      const ObjID arrow = BowArrow();
      if (arrow != OBJ_NULL)
      {
         AutoAppIPtr_(TraitManager, pTraitMan);
         const ObjID arch = pTraitMan->GetArchetype(arrow);
         const tSimTime now = GetSimTime();
         if (!g_aiming)
         {
            // Looked up again now and then: another level may be loaded.
            if (now < g_kindAt || now - g_kindAt > 10000)
               g_kindOf = OBJ_NULL;
            g_chosen = 0;
         }
         if (arch != g_kindOf)
         {
            ReadArrow(arrow);
            g_kindOf = arch;
            g_kindAt = now;
            g_chosen = 0;
         }
         g_aiming = TRUE;
      }
      ReadView(&w);
      if (g_aiming && g_kind && g_tune.strength > 0.0f)
      {
         const tSimTime now = GetSimTime();
         if (!g_chosen || now - g_chosen >= AIM_LOOK_MS)
         {
            Choose(&w);
            g_chosen = now ? now : 1;
         }
         Track();
         if (g_bodies)
         {
            sAimArrow q;
            ReadShot(&w, 1.0f, &q);
            best = AimWatch(&g_state, &w, g_body, g_bodies, &q, &g_tune, See, &w, &fit);
         }
      }
      else
         g_bodies = 0;
   }
   else
   {
      g_aiming = FALSE;
      g_bodies = 0;
      if (g_state.blend <= 0.0f)
      {
         g_step = dt;
         return FALSE;
      }
      w.zoom = PlayerCamera()->zoom;
   }

#ifdef WARN_ON
   const int before = g_state.id;
   static tSimTime since;
   sAimPlaceOf at;
   if (best >= 0)
      PlaceOf(&w, &g_body[best], &at);
#endif
   AimTurn(&g_state, &w, best >= 0 ? &g_body[best] : NULL, best >= 0 ? &fit : NULL,
           aiming, dt, turn, look, GamepadLookFullRate(), &g_tune, yaw, pitch);
#ifdef WARN_ON
   if (g_state.id != before)
   {
      if (before)
         printf("[aim] %d is let go after %.1f s\n", before, (GetSimTime() - since) * 0.001f);
      if (g_state.id)
         printf("[aim] goes along with %d: %.0f ft away, the sight is %.1f deg left, %.1f deg up of its "
                "chest\n", g_state.id, at.dist, at.left, at.up);
      since = GetSimTime();
   }
#endif
   g_step = dt;
   return TRUE;
}

// The arrow is about to leave with the direction it has on the bow.
EXTERN void BowAimRelease(ObjID arrow, float power)
{
   sAimView w;
   sAimArrow q;
   sAimFit fit;
   mxs_matrix mat;
   mxs_vector place;
   mxs_angvec ang;
   float dir[3];

   const ObjPos *pos = ObjPosGet(arrow);
   if (!pos || !g_aiming || !g_bodies || g_tune.strength <= 0.0f)
      return;
   place = pos->loc.vec;
   ang = pos->fac;
   mx_ang2mat(&mat, &ang);
   Copy(dir, &mat.vec[0]);

   ReadView(&w);
   ReadShot(&w, power, &q);
   const int i = AimPick(g_state.id, 0, &w, g_body, g_bodies, &q, &g_tune, AIM_SHOT_OUT, FALSE,
                         See, &w, &fit);
   if (i < 0)
   {
#ifdef WARN_ON
      printf("[aim] free shot, power %.2f, %d in view\n", power, g_bodies);
#endif
      return;
   }
   const BOOL open = ArcIsFree(&q, &fit, g_body[i].r);
   float part = 0.0f, shake[3];
   for (int k = 0; k < 3; k++)
      shake[k] = IsBowWobbling() ? dir[k] - w.f[k] : 0.0f;
   if (open)
      part = AimRelease(&w, &fit, &g_tune, dir);
   if (part > 0.0f)
   {
      // Tired arms still spoil the shot.
      float len = 0.0f;
      for (int k = 0; k < 3; k++)
      {
         dir[k] += shake[k] * part;
         len += dir[k] * dir[k];
      }
      len = sqrtf(len);
      const float unit = 65536.0f / 6.2831853f;
      ang.ty = (mxs_ang)(int)(-asinf(AimClamp(dir[2] / len, -1.0f, 1.0f)) * unit);
      ang.tz = (mxs_ang)(int)(atan2f(dir[1], dir[0]) * unit);
      ObjPosUpdate(arrow, &place, &ang);
      if (!IsBowWobbling())
         GuideStart(arrow, &g_body[i], g_info[i].last, &q, &fit, part);
   }
#ifdef WARN_ON
   WatchStart(arrow, g_body[i].id, &q, &fit);
   printf("[aim] shot at %d: %.0f ft, power %.2f, off by %.1f deg, %s, turned %.0f%%, "
          "%.2f s, speed %.1f %.1f %.1f, arrow %.0f ft/s gravity %.1f\n",
          g_body[i].id, fit.dist, power, fit.e / AIM_DEG, open ? "free" : "blocked",
          part * 100.0f, fit.t, g_body[i].v[0], g_body[i].v[1], g_body[i].v[2],
          q.speed, q.g);
#endif
}
