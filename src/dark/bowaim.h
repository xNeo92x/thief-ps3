// Aim assist for the bow with a controller: the arithmetic.
//
// No engine types here, so that a test program on the PC can run it.
// bowaim.cpp feeds it with the camera, the arrow and the creatures in view.
//
// The player aims with the sight of the bow, a loop of wire. It hangs below the
// middle of the view, so everything here is measured from the middle of the
// sight. While the bow is raised or drawn:
//  - the stick turns the view more slowly and with a finer curve, and a little
//    slower still while the sight is on a creature,
//  - the sight goes to the middle of a creature's chest when the bow is raised
//    towards it, or when the player moves the sight there and lets go of the
//    stick. It does so once,
//  - after that the view goes along with the creature, and the stick has the
//    last word: where the player puts the sight, it stays. Nothing draws it
//    back, and a creature that merely walks past does not take the view along,
//  - only the stick moves it to another place on the creature. A blow shakes
//    the view and a quick step gets ahead of it, but then the sight goes back to
//    its place (if it lost a bit each time, it would end up at the knees),
//  - an arrow released with the sight on a creature or right beside it leaves in
//    the direction that hits it at the height the sight shows: the creature's
//    movement and the arrow's drop are worked out,
//  - on its way that arrow is still turned by a few degrees if the creature does
//    not go on as it did.
//
// Units: feet, seconds; angles in radians, those given to the engine in turns
// (1 = 360 degrees).

#ifndef BOWAIM_H
#define BOWAIM_H

#include <math.h>

#define AIM_DEG 0.0174533f

// The middle of the sight in the view, as tangents. The bow is drawn with the
// camera's zoom, so this holds at every zoom.
#define AIM_SIGHT_DOWN  0.085f
#define AIM_SIGHT_RIGHT 0.009f

struct sAimView                  // the camera
{
   float eye[3];
   float f[3], l[3], u[3];       // forward, left, up
   float s[3];                   // through the middle of the sight, by AimSight
   float zoom;                   // 1 to 3 (the bow zooms after 3 s)
};

struct sAimBody                  // a creature
{
   int   id;
   float a[3], b[3];             // what one sees of it: the ends of its middle line
   float r;                      // and its radius around that line
   float lo[3], hi[3];           // the part of its middle that an arrow can hit
   float chest[3];               // the middle of its chest
   float c[3];                   // the same without the swaying of its steps
   float v[3];                   // how it moves
};

struct sAimArrow
{
   float s[3];                   // where it starts
   float w[3];                   // velocity it gets from the player
   float speed;
   float g;                      // its gravity
   float step;                   // length of a physics step
};

struct sAimFit                   // how the sight stands to a body
{
   float e;                      // angle left to it, 0 = on it
   int   on;                     // the sight itself is on it
   float p[3];                   // the point an arrow is meant for
   float k;                      // where that is between lo and hi (0 to 1)
   float dir[3];                 // direction in which the arrow hits it
   float t;                      // flight time
   float dist;
};

struct sAimTune
{
   float strength;               // 0 = only the finer stick, 1 = default, 2 = most
   float speed;                  // factor for the turn speed while aiming
};

struct sAimState
{
   int   id;                     // the body the view goes along with, 0 = none
   float o[3];                   // the sight's place on it: from its chest, in feet
   float s[3];                   // where the sight should point after the last frame
   float drawn;                  // how long it was on its way to the chest
   float held;                   // how long the player moved it about on the body
   int   own;                    // it is where the player wants it
   float up;                     // how long the bow is up
   float rest;                   // how long the stick was not used
   float blend;                  // 0 = normal stick, 1 = aiming
};

static inline float AimDot(const float *a, const float *b)
{
   return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static inline float AimClamp(float v, float lo, float hi)
{
   return v < lo ? lo : v > hi ? hi : v;
}

// 1 up to "in", 0 from "out" on, smooth between
static inline float AimFade(float e, float in, float out)
{
   if (e <= in)
      return 1.0f;
   if (e >= out)
      return 0.0f;
   const float x = (out - e) / (out - in);
   return x * x * (3.0f - 2.0f * x);
}

static inline float AimUnit(float *d)
{
   const float len = sqrtf(AimDot(d, d));
   if (len > 1e-6f)
      for (int i = 0; i < 3; i++)
         d[i] /= len;
   return len;
}

static inline void AimSight(sAimView *w)
{
   for (int i = 0; i < 3; i++)
      w->s[i] = w->f[i] - AIM_SIGHT_DOWN * w->u[i] - AIM_SIGHT_RIGHT * w->l[i];
   AimUnit(w->s);
}

// The body's new place is known: finds how it moves. "last" is its chest in the
// last frame, "fresh" tells that there is none.
static void AimTrack(sAimBody *b, float *last, int fresh, float dt)
{
   const float part = dt < 0.3f ? dt / 0.3f : 1.0f;
   const float back = 1.0f - expf(-dt / 0.25f);

   for (int i = 0; i < 3; i++)
   {
      const float at = b->chest[i];
      if (fresh)
      {
         b->v[i] = 0.0f;
         b->c[i] = at;
      }
      else
      {
         float v = (at - last[i]) / dt;
         if (v > 30.0f || v < -30.0f)
         {
            v = b->v[i];               // moved elsewhere at once
            b->c[i] = at;
         }
         b->v[i] += (v - b->v[i]) * part;
         b->c[i] += b->v[i] * dt;
         b->c[i] += (at - b->c[i]) * back;
      }
      last[i] = at;
   }
}

// The direction in which the arrow has to leave to meet the point p moving
// with v. Returns the flight time, or -1 if it cannot get there on the flat
// arc. The physics moves in steps (velocity first, then the place), so after n
// steps the drop is g/2 * t * (t + step).
static float AimSolve(const sAimArrow *q, const float *p, const float *v, float *dir)
{
   float d[3], m[3], r[3];
   for (int i = 0; i < 3; i++)
   {
      d[i] = p[i] - q->s[i];
      m[i] = v[i] - q->w[i];
   }
   const float dist = sqrtf(AimDot(d, d));
   if (q->speed < 1.0f || dist < 0.5f)
      return -1.0f;

   // h(t) = |way at t| / speed - t starts above zero and falls; its first zero
   // is the flat arc, found with Newton steps.
   float t = 0.0f;
   for (int n = 0; n < 32; n++)
   {
      float slope[3];
      for (int i = 0; i < 3; i++)
      {
         r[i] = d[i] + m[i] * t;
         slope[i] = m[i];
      }
      r[2] += 0.5f * q->g * t * (t + q->step);
      slope[2] += q->g * (t + 0.5f * q->step);
      const float len = sqrtf(AimDot(r, r));
      if (len < 0.01f)
         return -1.0f;
      const float h = len / q->speed - t;
      const float dh = AimDot(r, slope) / (len * q->speed) - 1.0f;
      if (dh > -0.05f)
         return -1.0f;           // turns up again before it reaches zero
      const float more = -h / dh;
      t += more;
      if (t < 0.0f || t > 4.0f)
         return -1.0f;
      if (fabsf(more) > 0.0003f)
         continue;
      for (int i = 0; i < 3; i++)
         dir[i] = r[i] / len;
      // Steeper than 35 degrees above the target is no aimed shot any more.
      return AimDot(dir, d) >= 0.82f * dist ? t : -1.0f;
   }
   return -1.0f;
}

// The point of the line from a to b nearest to the ray from "eye" along s:
// returns where it is on the line (0 to 1), d is the way to it.
static float AimNear(const float *eye, const float *s, const float *a, const float *b, float *d)
{
   float m[3], n[3];
   for (int i = 0; i < 3; i++)
   {
      m[i] = a[i] - eye[i];
      n[i] = b[i] - a[i];
   }
   const float ms = AimDot(m, s), ns = AimDot(n, s);
   const float nn = AimDot(n, n) - ns * ns;
   const float k = nn > 0.0001f ? AimClamp(-(AimDot(m, n) - ms * ns) / nn, 0.0f, 1.0f) : 0.5f;
   for (int i = 0; i < 3; i++)
      d[i] = m[i] + n[i] * k;
   return k;
}

// The angle between the ray along s and the body, 0 = on it. A place ahead of a
// moving body counts as well, as far as it gets in the arrow's time t.
static float AimBeside(const float *eye, const float *s, const sAimBody *b, float t)
{
   float d[3], x[3], y[3], yy = 0.0f, xy = 0.0f, ee = 0.0f;
   AimNear(eye, s, b->a, b->b, d);
   const float depth = AimDot(d, s), vs = AimDot(b->v, s);
   if (depth < 2.0f)
      return 9.0f;
   for (int i = 0; i < 3; i++)
   {
      x[i] = d[i] / depth - s[i];
      y[i] = (b->v[i] - s[i] * vs) * t / depth;
      yy += y[i] * y[i];
      xy += x[i] * y[i];
   }
   const float part = yy > 1e-8f ? AimClamp(-xy / yy, 0.0f, 1.0f) : 0.0f;
   for (int i = 0; i < 3; i++)
      ee += (x[i] + y[i] * part) * (x[i] + y[i] * part);
   const float e = sqrtf(ee) - b->r / depth;
   return e > 0.0f ? e : 0.0f;
}

// How the sight stands to a body. "raised": the bow just goes up and there is no
// sight yet, so the middle of the view counts as well. FALSE if the body is not
// before the camera or out of the arrow's reach.
static int AimMeasure(const sAimView *w, const sAimBody *b, const sAimArrow *q, int raised, sAimFit *o)
{
   float d[3];
   o->k = AimNear(w->eye, w->s, b->lo, b->hi, d);
   for (int i = 0; i < 3; i++)
      o->p[i] = w->eye[i] + d[i];
   o->dist = sqrtf(AimDot(d, d));
   if (o->dist < 2.0f || AimDot(d, w->f) < 0.4f * o->dist)
      return 0;
   o->t = AimSolve(q, o->p, b->v, o->dir);
   if (o->t < 0.0f)
      return 0;
   o->e = AimBeside(w->eye, w->s, b, o->t);
   o->on = o->e <= 0.0f;
   if (raised && !o->on)
   {
      const float e = AimBeside(w->eye, w->f, b, o->t);
      if (e < o->e)
         o->e = e;
   }
   return 1;
}

// Widths of the zones in degrees around a body, at zoom 1 and strength 1.
#define AIM_RAISE_OUT  7.0f      // the raised bow finds one
#define AIM_NEAR_IN    0.5f      // the view goes along with it
#define AIM_NEAR_OUT   3.0f      // not any more
#define AIM_SHOT_IN    1.0f      // the arrow is turned all the way
#define AIM_SHOT_OUT   2.5f      // not at all
#define AIM_KEEP       0.7f      // the body already followed wins by this much
#define AIM_RAISE_TIME 0.5f      // seconds in which raising the bow finds a body
#define AIM_DRAW_TIME  0.10f     // seconds in which the way to its chest shrinks to a third
#define AIM_OWN_TIME   0.35f     // seconds of steering on it that make the place the player's own
#define AIM_REST       0.15f     // seconds without the stick until it counts as let go
#define AIM_LATE_TIME  0.12f     // seconds in which what the sight is behind shrinks to a third
#define AIM_MOST       1.5f      // fastest turn along with a body, radians per second
#define AIM_DRAW_MOST  3.0f      // and on the way to its chest
#define AIM_GUIDE_RATE 20.0f     // degrees per second an arrow is turned in flight
#define AIM_GUIDE_MOST 6.0f      // and in all
#define AIM_RATE       0.30f     // turn speed while aiming, part of the normal one
#define AIM_CURVE      1.35f     // extra curve of the stick while aiming
#define AIM_RATE_UP    0.80f     // up and down a little slower still
#define AIM_SLOW       0.35f     // how much slower on a body

static inline float AimZone(const sAimView *w, const sAimTune *k, float deg)
{
   return deg * AIM_DEG * k->strength / (w->zoom > 1.0f ? w->zoom : 1.0f);
}

// The body nearest to the sight and less than "out" degrees from it, or -1.
// "keep" (an id) wins if another one is about as near, "only" (an id or 0) rules
// out all others. "see" tells whether nothing stands between; it is asked only
// for bodies that would be chosen.
static int AimPick(int keep, int only, const sAimView *w, const sAimBody *b, int n,
                   const sAimArrow *q, const sAimTune *k, float out, int raised,
                   int (*see)(int index, const sAimFit *fit, void *data), void *data,
                   sAimFit *fit)
{
   unsigned done = 0;
   const float limit = AimZone(w, k, out);
   sAimFit f[16];
   if (n > 16)
      n = 16;
   for (int i = 0; i < n; i++)
      if ((only && b[i].id != only) || !AimMeasure(w, &b[i], q, raised, &f[i]) || f[i].e >= limit)
         done |= 1u << i;
   for (int tries = 0; tries < 3; tries++)
   {
      int best = -1;
      float least = 0.0f;
      for (int i = 0; i < n; i++)
      {
         if (done & (1u << i))
            continue;
         const float e = f[i].e - (keep && keep == b[i].id ? AimZone(w, k, AIM_KEEP) : 0.0f)
                         + 0.00002f * f[i].dist;      // equal: the nearer one
         if (best < 0 || e < least)
         {
            best = i;
            least = e;
         }
      }
      if (best < 0)
         return -1;
      if (!see || see(best, &f[best], data))
      {
         *fit = f[best];
         return best;
      }
      done |= 1u << best;
   }
   return -1;
}

// The body that has to do with the view in this frame, for AimTurn, or -1. While
// the stick rests that is only the one the view already goes along with.
static int AimWatch(const sAimState *st, const sAimView *w, const sAimBody *b, int n,
                    const sAimArrow *q, const sAimTune *k,
                    int (*see)(int index, const sAimFit *fit, void *data), void *data, sAimFit *fit)
{
   const int raised = st->up <= AIM_RAISE_TIME;
   const int rests = st->rest >= AIM_REST;
   const int drawn = st->id && !st->own && st->drawn > 0.0f && st->rest > 0.0f;

   if (!st->id && rests && !raised)
      return -1;
   return AimPick(st->id, st->id && (rests || drawn) ? st->id : 0, w, b, n, q, k,
                  raised || drawn ? AIM_RAISE_OUT : AIM_NEAR_OUT, raised || drawn, see, data, fit);
}

// The way from direction s to direction d: yaw to the left, pitch upwards.
static void AimWay(const float *s, const float *d, float *yaw, float *pitch)
{
   *yaw = atan2f(s[0] * d[1] - s[1] * d[0], s[0] * d[0] + s[1] * d[1]);
   *pitch = asinf(AimClamp(d[2], -1.0f, 1.0f)) - asinf(AimClamp(s[2], -1.0f, 1.0f));
}

// Where a body at the way d is met by the sight along s: from its middle, across
// the line of view.
static void AimPlace(const float *s, const float *d, float *o)
{
   const float depth = AimDot(d, s);
   for (int i = 0; i < 3; i++)
      o[i] = s[i] * depth - d[i];
}

// What the stick and the body's movement make together: the faster one if both
// go the same way. The other way the stick takes over, from a third of its
// deflection on completely.
static inline float AimBoth(float stick, float along, float push)
{
   if (stick * along >= 0.0f)
      return fabsf(stick) > fabsf(along) ? stick : along;
   return stick + along * (1.0f - AimClamp(3.0f * push, 0.0f, 1.0f));
}

// One frame of aiming. "turn" and "look" are the stick's normal rates (turns
// per second, right and down positive), "full" the rate at full deflection.
// The result is how far the view turns in this frame: yaw to the left, pitch
// upwards, in turns. "b" is the body chosen by AimWatch (NULL: none).
static void AimTurn(sAimState *st, const sAimView *w, const sAimBody *b, const sAimFit *fit,
                    int aiming, float dt, float turn, float look, float full,
                    const sAimTune *k, float *yaw, float *pitch)
{
   const float circle = 6.2831853f;
   const float most = full > 0.01f ? full : 0.01f;
   const float m = sqrtf(turn * turn + look * look) / most;
   const int   pushed = m > 0.01f, raised = st->up <= AIM_RAISE_TIME;
   float d[3], near_ = 0.0f, slow = 0.0f, alongYaw = 0.0f, alongPitch = 0.0f;
   int   keeps = 0;              // the sight keeps its place on the body

   st->blend = AimClamp(st->blend + (aiming ? dt / 0.25f : -dt / 0.15f), 0.0f, 1.0f);
   st->up = aiming ? st->up + dt : 0.0f;
   st->rest = pushed ? 0.0f : st->rest + dt;

   if (!aiming || !b || !fit)
      st->id = 0;
   else
   {
      for (int i = 0; i < 3; i++)
         d[i] = b->c[i] - w->eye[i];
      if (st->id != b->id)
      {
         // Only the player catches one: he raises the bow or moves the sight.
         st->id = raised || st->rest < AIM_REST ? b->id : 0;
         st->own = 0;
         st->held = st->drawn = 0.0f;
         AimPlace(w->s, d, st->o);
         for (int i = 0; i < 3; i++)
            st->s[i] = w->s[i];
      }
   }

   if (st->id)
   {
      const float dist = sqrtf(AimDot(d, d));
      float limit = AIM_MOST * dt, to[3], cy, cp;
      near_ = AimFade(fit->e, AimZone(w, k, AIM_NEAR_IN), AimZone(w, k, AIM_NEAR_OUT));

      if (pushed)
      {
         // The player takes over: at once if the sight was on its way, else
         // when he has moved it about on the body for a moment.
         if (fit->on && !raised)
            st->held += dt;
         if (st->drawn > 0.0f || st->held > AIM_OWN_TIME)
            st->own = 1;
         slow = near_;
         if (!fit->on)
         {
            // beside it only on the way to it, never on the way out
            for (int i = 0; i < 3; i++)
               to[i] = d[i] / dist;
            AimWay(w->s, to, &cy, &cp);
            const float way = sqrtf(cy * cy + cp * cp);
            slow *= AimClamp(0.5f - 2.0f * (turn * cy + look * cp) / (m * most * (way + 1e-6f)), 0.0f, 1.0f);
         }
      }
      else if (!st->own)
      {
         // to the middle of its chest, softly at first
         st->drawn += dt;
         const float left = expf(-dt * k->strength * AimClamp(st->drawn / 0.1f, 0.0f, 1.0f) / AIM_DRAW_TIME);
         for (int i = 0; i < 3; i++)
            st->o[i] *= left;
         if (AimDot(st->o, st->o) < 0.000003f * dist * dist)
            st->own = 1;               // 0.1 degrees: there
         near_ = 1.0f;
         limit = AIM_DRAW_MOST * dt;
      }

      for (int i = 0; i < 3; i++)
         to[i] = d[i] + st->o[i];
      AimUnit(to);
      if (to[0] * to[0] + to[1] * to[1] > 0.05f)
      {
         const int settled = !pushed && st->own;
         if (settled)                  // its place counts, not where it is just now
            near_ = AimFade(AimBeside(w->eye, to, b, fit->t), AimZone(w, k, AIM_NEAR_IN), AimZone(w, k, AIM_NEAR_OUT));
         const float all = near_ * AimClamp(k->strength, 0.0f, 1.0f);
         // the body's and the player's movement at once, what was missing before
         // it (a blow, a step too quick for the limit) softly
         const float late = expf(-dt / AIM_LATE_TIME);
         AimWay(w->s, to, &alongYaw, &alongPitch);
         AimWay(w->s, st->s, &cy, &cp);
         alongYaw = all * AimClamp(alongYaw - cy * late, -limit, limit);
         alongPitch = all * AimClamp(alongPitch - cp * late, -limit, limit);
         keeps = settled && all >= 1.0f;
         if (keeps)
            for (int i = 0; i < 3; i++)
               st->s[i] = to[i];
      }
   }

   // the stick: a finer curve on the deflection, then the slower rate
   float rate = 1.0f, up = 1.0f;
   if (pushed)
   {
      const float fine = AIM_RATE * k->speed * powf(m < 1.0f ? m : 1.0f, AIM_CURVE - 1.0f)
                         * (1.0f - AimClamp(AIM_SLOW * k->strength, 0.0f, 0.8f) * slow)
                         / (w->zoom > 1.0f ? w->zoom : 1.0f);
      rate = 1.0f + st->blend * (fine - 1.0f);
      up = 1.0f + st->blend * (AIM_RATE_UP - 1.0f);
   }
   const float allYaw = AimBoth(-turn * rate * dt * circle, alongYaw, fabsf(turn) / most);
   const float allPitch = AimBoth(-look * rate * up * dt * circle, alongPitch, fabsf(look) / most);

   if (st->id && !keeps)
   {
      const float heading = atan2f(w->s[1], w->s[0]) + allYaw;
      const float height = asinf(AimClamp(w->s[2], -1.0f, 1.0f)) + allPitch;
      st->s[0] = cosf(height) * cosf(heading);
      st->s[1] = cosf(height) * sinf(heading);
      st->s[2] = sinf(height);
      AimPlace(st->s, d, st->o);
   }
   *yaw = allYaw / circle;
   *pitch = allPitch / circle;
}

// The arrow leaves: "dir" is the direction it has, and gets the one it should
// take. Returns how much it was turned towards the hit (0 to 1).
static float AimRelease(const sAimView *w, const sAimFit *fit, const sAimTune *k, float *dir)
{
   const float part = AimFade(fit->e, AimZone(w, k, AIM_SHOT_IN), AimZone(w, k, AIM_SHOT_OUT));
   if (part <= 0.0f)
      return 0.0f;
   float r[3];
   for (int i = 0; i < 3; i++)
      r[i] = dir[i] + (fit->dir[i] - dir[i]) * part;
   if (AimUnit(r) < 0.1f)
      return 0.0f;
   for (int i = 0; i < 3; i++)
      dir[i] = r[i];
   return part;
}

// An arrow on its way: "q" is its place, speed and gravity now, "dir" its
// direction, "p" the point it is meant for, which moves with v. Turns it towards
// the hit by no more than its rate allows; "left" is the turn it may still take.
static void AimGuide(const sAimArrow *q, const float *p, const float *v, const sAimTune *k,
                     float dt, float *dir, float *left)
{
   float want[3], r[3];
   const float t = AimSolve(q, p, v, want);
   if (t < 0.03f)
      return;
   for (int i = 0; i < 3; i++)
      r[i] = want[i] - dir[i];
   const float turn = sqrtf(AimDot(r, r));
   float most = AIM_GUIDE_RATE * AIM_DEG * k->strength * dt;
   if (most > *left)
      most = *left;
   if (turn < 1e-5f || most <= 0.0f)
      return;
   const float part = turn > most ? most / turn : 1.0f;
   for (int i = 0; i < 3; i++)
      r[i] = dir[i] + r[i] * part;
   AimUnit(r);
   for (int i = 0; i < 3; i++)
      dir[i] = r[i];
   *left -= turn * part;
}

#endif
