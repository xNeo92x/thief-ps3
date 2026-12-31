// Tests of the bow's aim assist (src/dark/bowaim.h) on the PC: the hold of the
// view on a body's middle, letting go with the stick, and where arrows hit.
//
//   bowaim_test                 the checks, exit code 1 if one fails
//   bowaim_test FILE [FROM TO]  how well it does with movements recorded in the
//                               game: lines "ms x y z" of a creature's place
//
// tools/ps3/pctests/run.sh builds and runs it.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <vector>
#include <algorithm>

#include "../../../src/dark/bowaim.h"

static const float kStep = 1.0f / 60.0f;
static const float kFull = 0.55f;         // turns per second at full deflection
static int g_failed = 0;

static void Check(const char *what, float value, float most)
{
   const bool ok = value <= most;
   printf("%-6s %-66s %7.3f (at most %.3f)\n", ok ? "ok" : "FAILED", what, value, most);
   if (!ok)
      g_failed++;
}

struct Vec { float x, y, z; };

// A target's place at a time
typedef Vec (*Way)(float t);

static Vec Still(float) { return {25.0f, 0.0f, 3.4f}; }
// a guard's walk across the view: 2.6 ft/s, swaying and bobbing
static Vec Across(float t) { return {25.0f + 0.2f * sinf(6.0f * t), -10.0f + 2.6f * t, 3.4f + 0.05f * sinf(12.0f * t)}; }
static Vec Towards(float t) { return {45.0f - 2.6f * t, 0.2f * sinf(6.0f * t), 3.4f + 0.05f * sinf(12.0f * t)}; }
static Vec Run(float t) { return {30.0f, -20.0f + 11.0f * t, 3.4f + 0.1f * sinf(18.0f * t)}; }
static Vec Circle(float t) { return {25.0f + 3.0f * cosf(0.87f * t), 3.0f * sinf(0.87f * t), 3.4f}; }
static Vec Turns(float t)        // turns back every two seconds
{
   const float u = fmodf(t, 4.0f);
   return {25.0f, 2.6f * (u < 2.0f ? u : 4.0f - u), 3.4f};
}
static std::vector<Vec> g_recorded;       // one per frame
static Vec Recorded(float t)
{
   const float at = AimClamp(t / kStep, 0.0f, (float)g_recorded.size() - 1.001f);
   const int i = (int)at;
   const float k = at - i;
   const Vec &a = g_recorded[i], &b = g_recorded[i + 1];
   return {a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k};
}

struct Sim
{
   Way way;
   float t;
   float eye[3];
   float yaw, pitch;             // radians, left and up
   sAimState st;
   sAimTune tune;
   sAimBody body;
   float last[3];
   bool fresh;

   Sim(Way w, float from, float x = 0.0f, float y = 0.0f, float z = 5.5f) : way(w), t(from), fresh(true)
   {
      eye[0] = x; eye[1] = y; eye[2] = z;
      memset(&st, 0, sizeof st);
      memset(&body, 0, sizeof body);
      tune.strength = tune.speed = 1.0f;
      body.id = 7;
      Place();
      float ey, ep;
      yaw = pitch = 0.0f;
      Error(&ey, &ep);
      yaw = ey; pitch = ep;
   }
   void Place()
   {
      const Vec p = way(t);
      body.a[0] = body.b[0] = p.x;
      body.a[1] = body.b[1] = p.y;
      body.a[2] = p.z;
      body.b[2] = p.z + 1.55f;
      body.r = 1.1f;
      AimTrack(&body, last, fresh, kStep);
      fresh = false;
   }
   void View(sAimView *w) const
   {
      for (int i = 0; i < 3; i++)
         w->eye[i] = eye[i];
      const float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
      w->f[0] = cy * cp; w->f[1] = sy * cp; w->f[2] = sp;
      w->l[0] = -sy; w->l[1] = cy; w->l[2] = 0.0f;
      w->u[0] = -cy * sp; w->u[1] = -sy * sp; w->u[2] = cp;
      w->zoom = 1.0f;
   }
   // from the view to the body's real middle, radians
   void Error(float *ey, float *ep) const
   {
      const float x = 0.5f * (body.a[0] + body.b[0]) - eye[0], y = 0.5f * (body.a[1] + body.b[1]) - eye[1],
                  z = 0.5f * (body.a[2] + body.b[2]) - eye[2];
      *ey = atan2f(y, x) - yaw;
      *ep = atan2f(z, sqrtf(x * x + y * y)) - pitch;
   }
   float Off() const             // degrees
   {
      float ey, ep;
      Error(&ey, &ep);
      return sqrtf(ey * ey + ep * ep) / AIM_DEG;
   }
   void Arrow(sAimArrow *q) const
   {
      sAimView w;
      View(&w);
      for (int i = 0; i < 3; i++)
      {
         q->s[i] = eye[i] + w.f[i] * 1.0f - w.l[i] * 0.3f - w.u[i] * 0.3f;
         q->w[i] = 0.0f;
      }
      q->speed = 60.0f;
      q->g = 21.1f;
      q->step = kStep;
   }
   // one frame with the stick at (right, down), each -1 to 1
   bool Frame(float right = 0.0f, float down = 0.0f, bool aiming = true)
   {
      t += kStep;
      Place();
      sAimView w;
      sAimArrow q;
      sAimFit fit;
      View(&w);
      Arrow(&q);
      const int i = AimPick(&st, &w, &body, 1, &q, &tune, AIM_NEAR_OUT, NULL, NULL, &fit);
      float dy, dp;
      AimTurn(&st, &w, i >= 0 ? &body : NULL, i >= 0 ? &fit : NULL, aiming, kStep, right * kFull, down * kFull,
              kFull, &tune, &dy, &dp);
      yaw += dy * 6.2831853f;
      pitch += dp * 6.2831853f;
      return i >= 0;
   }
   // Releases an arrow now. Returns how far its way passes the body's middle
   // line, in feet; *side is the part of it to the side.
   float Shoot(bool guide, float *side = NULL, float *turned = NULL)
   {
      sAimView w;
      sAimArrow q;
      sAimFit fit;
      View(&w);
      Arrow(&q);
      const int i = AimPick(&st, &w, &body, 1, &q, &tune, AIM_SHOT_OUT, NULL, NULL, &fit);
      float dir[3] = {w.f[0], w.f[1], w.f[2]}, v[3], x[3], left = AIM_GUIDE_MOST * AIM_DEG;
      if (i >= 0)
         AimRelease(&w, &fit, &tune, dir);
      for (int k = 0; k < 3; k++)
      {
         v[k] = dir[k] * q.speed;
         x[k] = q.s[k];
      }
      const Sim keep = *this;
      float miss = 99.0f;
      for (int n = 0; n < 200; n++)
      {
         if (guide && i >= 0)
         {
            sAimArrow now = q;
            float p[3], d[3];
            now.speed = sqrtf(AimDot(v, v));
            for (int k = 0; k < 3; k++)
            {
               now.s[k] = x[k];
               now.w[k] = 0.0f;
               p[k] = body.a[k] + (body.b[k] - body.a[k]) * fit.k;
               d[k] = v[k] / now.speed;
            }
            AimGuide(&now, p, body.v, &tune, kStep, d, &left);
            for (int k = 0; k < 3; k++)
               v[k] = d[k] * now.speed;
         }
         v[2] -= q.g * kStep;
         const float old[3] = {x[0], x[1], x[2]};
         for (int k = 0; k < 3; k++)
            x[k] += v[k] * kStep;
         t += kStep;
         Place();
         // where this step passes the middle
         float c[3], s[3], ss = 0.0f, cs = 0.0f;
         for (int k = 0; k < 3; k++)
         {
            c[k] = body.a[k] + (body.b[k] - body.a[k]) * (i >= 0 ? fit.k : 0.5f) - old[k];
            s[k] = x[k] - old[k];
            ss += s[k] * s[k];
            cs += c[k] * s[k];
         }
         const float at = cs / ss;
         float o[3];
         for (int k = 0; k < 3; k++)
            o[k] = s[k] * at - c[k];
         miss = sqrtf(AimDot(o, o));
         if (side)
            *side = (o[0] * s[1] - o[1] * s[0]) / sqrtf(s[0] * s[0] + s[1] * s[1]);
         if (at <= 1.0f)
            break;
      }
      if (turned)
         *turned = AIM_GUIDE_MOST - left / AIM_DEG;
      *this = keep;
      return miss;
   }
};

// The greatest error in degrees between two times after the start
static float Hold(Way way, float beside, float from, float to, float vx = 0.0f, float vy = 0.0f)
{
   Sim s(way, 0.0f);
   s.yaw += beside * AIM_DEG;
   float most = 0.0f;
   for (float t = 0.0f; t < to; t += kStep)
   {
      s.eye[0] += vx * kStep;
      s.eye[1] += vy * kStep;
      s.Frame();
      if (t >= from)
         most = std::max(most, s.Off());
   }
   return most;
}

// The worst of many shots, with the view held on the target before each
static float Shots(Way way, float from, float to, bool guide)
{
   Sim s(way, from);
   float most = 0.0f;
   int n = 0;
   while (s.t < to)
   {
      s.Frame();
      if (++n > 60 && n % 7 == 0)
         most = std::max(most, s.Shoot(guide));
   }
   return most;
}

static void Checks()
{
   Check("still, from 2 degrees beside, after 0.6 s: degrees off", Hold(Still, 2.0f, 0.6f, 3.0f), 0.1f);
   Check("still, from 5 degrees beside, after 1.2 s", Hold(Still, 5.0f, 1.2f, 3.0f), 0.1f);
   Check("walks across, from 2 degrees beside, after 1 s", Hold(Across, 2.0f, 1.0f, 7.0f), 0.35f);
   Check("walks towards the archer, after 1 s", Hold(Towards, -2.0f, 1.0f, 10.0f), 0.5f);
   Check("runs across, after 1 s", Hold(Run, 1.0f, 1.0f, 3.5f), 0.6f);
   Check("the player walks past it, after 1 s", Hold(Still, 2.0f, 1.0f, 4.0f, 0.0f, 4.0f), 0.1f);
   {
      // no swinging past the middle
      Sim s(Still, 0.0f);
      s.yaw += 3.0f * AIM_DEG;
      float over = 0.0f, ey, ep;
      for (int i = 0; i < 120; i++)
      {
         s.Frame();
         s.Error(&ey, &ep);
         over = std::max(over, ey / AIM_DEG);
      }
      Check("degrees it swings past the middle", over, 0.02f);
   }
   for (float stick : {1.0f, 0.6f})
   {
      Sim s(Still, 0.0f);
      for (int i = 0; i < 60; i++)
         s.Frame();
      int n = 0;
      while (n < 600 && s.Frame(stick, 0.0f))
         n++;
      char what[80];
      snprintf(what, sizeof what, "seconds until the stick at %.1f has left the target", stick);
      Check(what, n * kStep, stick == 1.0f ? 0.5f : 0.9f);
   }
   {
      Sim s(Still, 0.0f);
      for (int i = 0; i < 180; i++)
         s.Frame(0.0f, -0.25f);
      float ey, ep;
      s.Error(&ey, &ep);
      Check("a small push upwards keeps the view on the body: degrees above", -ep / AIM_DEG, 2.6f);
      Check("and does move it: degrees missing to 0.5 above", 0.5f + ep / AIM_DEG, 0.0f);
   }
   {
      Sim s(Still, 0.0f);
      s.tune.strength = 0.0f;
      s.yaw += 2.0f * AIM_DEG;
      const float before = s.yaw;
      for (int i = 0; i < 60; i++)
         s.Frame();
      Check("strength 0 leaves the view alone: degrees turned", fabsf(s.yaw - before) / AIM_DEG, 0.0f);
   }
   Check("arrow at a still target: feet beside its middle", Shots(Still, 0.0f, 3.0f, true), 0.03f);
   Check("walks across", Shots(Across, 0.0f, 7.0f, true), 0.2f);
   Check("walks towards the archer", Shots(Towards, 0.0f, 12.0f, true), 0.3f);
   Check("runs across", Shots(Run, 0.0f, 3.5f, true), 0.3f);
   Check("goes in a circle", Shots(Circle, 0.0f, 12.0f, true), 0.2f);
   Check("turns back now and then", Shots(Turns, 0.0f, 12.0f, true), 0.9f);
}

static float At(std::vector<float> v, float part)
{
   std::sort(v.begin(), v.end());
   return v.empty() ? 0.0f : v[(size_t)(part * (v.size() - 1))];
}

static int Measure(const char *file, float from, float to)
{
   FILE *f = fopen(file, "r");
   if (!f)
      return 1;
   std::vector<float> when;
   std::vector<Vec> places;
   float ms, x, y, z;
   while (fscanf(f, "%f %f %f %f", &ms, &x, &y, &z) == 4)
      if (ms * 0.001f >= from && ms * 0.001f <= to && (when.empty() || ms > when.back()))
      {
         when.push_back(ms);
         places.push_back({x, y, z});
      }
   fclose(f);
   size_t i = 0;
   for (float t = when[0]; t < when.back() && i + 1 < when.size(); t += 1000.0f * kStep)
   {
      while (i + 2 < when.size() && when[i + 1] <= t)
         i++;
      const float k = (t - when[i]) / (when[i + 1] - when[i]);
      const Vec &a = places[i], &b = places[i + 1];
      g_recorded.push_back({a.x + (b.x - a.x) * k, a.y + (b.y - a.y) * k, a.z + (b.z - a.z) * k});
   }
   float mx = 0, my = 0;
   for (const Vec &p : g_recorded) { mx += p.x; my += p.y; }
   mx /= g_recorded.size(); my /= g_recorded.size();
   printf("%s: %.1f s\n", file, g_recorded.size() * kStep);
   for (float dist : {12.0f, 25.0f, 45.0f})
      for (int side = 0; side < 2; side++)
      {
         Sim s(Recorded, 0.0f, mx - (side ? 0.0f : dist), my - (side ? dist : 0.0f), 5.5f);
         std::vector<float> off, free_, guided, turned;
         int n = 0;
         while (s.t < g_recorded.size() * kStep - 2.0f)
         {
            s.Frame();
            if (++n <= 60)
               continue;
            off.push_back(s.Off());
            if (n % 6 == 0)
            {
               float turn;
               free_.push_back(s.Shoot(false));
               guided.push_back(s.Shoot(true, NULL, &turn));
               turned.push_back(turn);
            }
         }
         printf("%3.0f ft, %s: view off %.2f, 90%% %.2f, most %.2f deg; arrow off %.2f, 90%% %.2f, most %.2f ft; "
                "guided %.2f, 90%% %.2f, most %.2f ft (turned 90%% %.1f deg)\n", dist, side ? "from y" : "from x",
                At(off, 0.5f), At(off, 0.9f), At(off, 1.0f), At(free_, 0.5f), At(free_, 0.9f), At(free_, 1.0f),
                At(guided, 0.5f), At(guided, 0.9f), At(guided, 1.0f), At(turned, 0.9f));
      }
   return 0;
}

int main(int argc, char **argv)
{
   if (argc > 1)
      return Measure(argv[1], argc > 2 ? atof(argv[2]) : 0.0f, argc > 3 ? atof(argv[3]) : 1e9f);
   Checks();
   printf(g_failed ? "%d failed\n" : "all ok\n", g_failed);
   return g_failed != 0;
}
