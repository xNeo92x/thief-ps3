// Tests of the bow's aim assist (src/dark/bowaim.h) on the PC: how the sight gets
// to a creature's chest and stays with it, that the stick has the last word, and
// where arrows hit.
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

// A target's place at a time: its hips, 3.4 feet above the floor
typedef Vec (*Way)(float t);

static Vec Still(float) { return {25.0f, 0.0f, 3.4f}; }
// a guard's walk across the view: 2.6 ft/s, swaying and bobbing
static Vec Across(float t) { return {25.0f + 0.2f * sinf(6.0f * t), -10.0f + 2.6f * t, 3.4f + 0.05f * sinf(12.0f * t)}; }
static Vec Towards(float t) { return {45.0f - 2.6f * t, 0.2f * sinf(6.0f * t), 3.4f + 0.05f * sinf(12.0f * t)}; }
static Vec Run(float t) { return {30.0f, -20.0f + 11.0f * t, 3.4f + 0.1f * sinf(18.0f * t)}; }
static Vec Circle(float t) { return {25.0f + 3.0f * cosf(0.87f * t), 3.0f * sinf(0.87f * t), 3.4f}; }
static Vec Dodge(float t)        // a quick step to the side after a second, too quick for the view
{
   return {25.0f, AimClamp(12.0f * (t - 1.0f), 0.0f, 2.0f), 3.4f};
}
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

static const float kLow = -0.6f, kHigh = 1.55f + 0.72f;     // what an arrow can hit, from the hips
static const float kChest = 1.15f;                          // the middle of the chest

struct Sim
{
   Way way;
   float t;
   float eye[3];
   float yaw, pitch;             // of the view, radians, left and up
   float restYaw, restPitch;     // as in headmove.c: less than one angle unit
   sAimState st;
   sAimTune tune;
   sAimBody body;
   float last[3];
   bool fresh;

   // The sight starts on the middle of the chest.
   Sim(Way w, float from, float x = 0.0f, float y = 0.0f, float z = 5.5f) : way(w), t(from), fresh(true)
   {
      eye[0] = x; eye[1] = y; eye[2] = z;
      memset(&st, 0, sizeof st);
      memset(&body, 0, sizeof body);
      tune.strength = tune.speed = 1.0f;
      restYaw = restPitch = 0.0f;
      body.id = 7;
      Place();
      yaw = pitch = 0.0f;
      for (int i = 0; i < 3; i++)
      {
         float left, up;
         Beside(&left, &up);
         yaw -= left; pitch -= up;
      }
   }
   // the bow is up for so long that raising it finds nothing any more
   void Ready() { st.up = 9.0f; st.rest = 9.0f; st.blend = 1.0f; }
   void Place()
   {
      const Vec p = way(t);
      body.a[0] = body.b[0] = body.lo[0] = body.hi[0] = body.chest[0] = p.x;
      body.a[1] = body.b[1] = body.lo[1] = body.hi[1] = body.chest[1] = p.y;
      body.a[2] = p.z - 2.3f;
      body.b[2] = p.z + 1.55f;
      body.lo[2] = p.z + kLow;
      body.hi[2] = p.z + kHigh;
      body.chest[2] = p.z + kChest;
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
      AimSight(w);
   }
   // the sight, seen from the chest: radians
   void Beside(float *left, float *up) const
   {
      sAimView w;
      float d[3];
      View(&w);
      for (int i = 0; i < 3; i++)
         d[i] = body.chest[i] - eye[i];
      AimUnit(d);
      AimWay(d, w.s, left, up);
   }
   float Off() const             // degrees
   {
      float left, up;
      Beside(&left, &up);
      return sqrtf(left * left + up * up) / AIM_DEG;
   }
   float Left() const { float left, up; Beside(&left, &up); return left / AIM_DEG; }
   float Up() const { float left, up; Beside(&left, &up); return up / AIM_DEG; }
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
   // one frame with the stick at (right, down), each -1 to 1; true: the view
   // goes along with the target
   bool Frame(float right = 0.0f, float down = 0.0f, bool aiming = true)
   {
      t += kStep;
      Place();
      sAimView w;
      sAimArrow q;
      sAimFit fit;
      View(&w);
      Arrow(&q);
      const int i = aiming ? AimWatch(&st, &w, &body, 1, &q, &tune, NULL, NULL, &fit) : -1;
      float dy, dp;
      AimTurn(&st, &w, i >= 0 ? &body : NULL, i >= 0 ? &fit : NULL, aiming, kStep, right * kFull, down * kFull,
              kFull, &tune, &dy, &dp);
      // the engine's angles have 65536 steps
      const float y = dy * 65536.0f + restYaw, p = dp * 65536.0f + restPitch;
      restYaw = y - (float)(int)y;
      restPitch = p - (float)(int)p;
      yaw += (int)y * 6.2831853f / 65536.0f;
      pitch += (int)p * 6.2831853f / 65536.0f;
      return st.id != 0;
   }
   void Frames(float seconds, float right = 0.0f, float down = 0.0f)
   {
      for (int n = (int)(seconds / kStep + 0.5f); n > 0; n--)
         Frame(right, down);
   }
   // A sword hits the player, as recorded in the game: within two frames the view
   // jumps up by 0.9 degrees and the eye down by 0.2 feet, both come back.
   void Blow()
   {
      const float height = eye[2];
      for (int n = 0; n < 40; n++)
      {
         pitch += (n == 0 ? 0.65f : n == 1 ? 0.25f : n < 11 ? -0.1f : 0.0f) * AIM_DEG;
         eye[2] = height - (n < 1 ? 0.1f : n < 11 ? 0.2f * (11 - n) / 10.0f : 0.0f);
         Frame();
      }
   }
   // Releases an arrow now. Returns how far its way passes the point it is meant
   // for, in feet; *height is this point's height above the hips.
   float Shoot(bool guide, float *height = NULL, float *turned = NULL)
   {
      sAimView w;
      sAimArrow q;
      sAimFit fit;
      View(&w);
      Arrow(&q);
      const int i = AimPick(st.id, 0, &w, &body, 1, &q, &tune, AIM_SHOT_OUT, 0, NULL, NULL, &fit);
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
      if (height)
         *height = i >= 0 ? kLow + (kHigh - kLow) * fit.k : -99.0f;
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
               p[k] = body.lo[k] + (body.hi[k] - body.lo[k]) * fit.k;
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
         // where this step passes the point
         float c[3], s[3], ss = 0.0f, cs = 0.0f;
         for (int k = 0; k < 3; k++)
         {
            c[k] = body.lo[k] + (body.hi[k] - body.lo[k]) * (i >= 0 ? fit.k : 0.5f) - old[k];
            s[k] = x[k] - old[k];
            ss += s[k] * s[k];
            cs += c[k] * s[k];
         }
         const float at = cs / ss;
         float o[3];
         for (int k = 0; k < 3; k++)
            o[k] = s[k] * at - c[k];
         miss = sqrtf(AimDot(o, o));
         if (at <= 1.0f)
            break;
      }
      if (turned)
         *turned = AIM_GUIDE_MOST - left / AIM_DEG;
      *this = keep;
      return miss;
   }
};

// The bow is raised with the sight so many degrees beside the chest: how far it
// is from it at most, in degrees, between two times after that.
static float Hold(Way way, float left, float up, float from, float to, float vx = 0.0f, float vy = 0.0f)
{
   Sim s(way, 0.0f);
   s.yaw += left * AIM_DEG;
   s.pitch += up * AIM_DEG;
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

// The worst of many shots, with the bow held on the target before each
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
   // raising the bow
   Check("raised 2 degrees beside a guard: degrees from his chest after 0.5 s", Hold(Still, 2.0f, 0.0f, 0.5f, 3.0f), 0.12f);
   Check("raised with his chest in the middle of the view, after 0.6 s", Hold(Still, 0.5f, -4.9f, 0.6f, 3.0f), 0.12f);
   Check("raised 8 degrees beside, after 0.6 s", Hold(Still, -8.0f, -3.0f, 0.6f, 3.0f), 0.12f);
   Check("he walks across, after 0.7 s", Hold(Across, 2.0f, 0.0f, 0.7f, 7.0f), 0.35f);
   // the swaying of his steps, which the sight does not follow, is 0.6 degrees at the end
   Check("he comes nearer", Hold(Towards, -2.0f, 0.0f, 0.7f, 10.0f), 0.65f);
   Check("he runs across, after 1 s", Hold(Run, 1.0f, 0.0f, 1.0f, 3.5f), 0.6f);
   Check("the player walks past him", Hold(Still, 2.0f, 0.0f, 0.7f, 4.0f, 0.0f, 4.0f), 0.12f);
   {
      Sim s(Still, 0.0f);
      s.yaw += 12.0f * AIM_DEG;
      s.Frames(2.0f);
      Check("raised 12 degrees beside: the view stays, degrees turned", fabsf(s.Left() - 12.0f), 0.0f);
   }
   {
      // no swinging past the chest
      Sim s(Still, 0.0f);
      s.yaw += 3.0f * AIM_DEG;
      float over = 0.0f;
      for (int i = 0; i < 120; i++)
      {
         s.Frame();
         over = std::max(over, -s.Left());
      }
      Check("degrees it swings past the chest", over, 0.02f);
   }

   // the stick has the last word
   for (int walks = 0; walks < 2; walks++)
   {
      Sim s(walks ? Across : Still, 0.0f);
      s.Frames(1.0f);
      const float before = s.Up();
      s.Frames(0.3f, 0.0f, -0.3f);
      const float moved = s.Up();
      float back = 0.0f, side = 0.0f;
      for (int i = 0; i < 240; i++)
      {
         s.Frame();
         back = std::max(back, fabsf(s.Up() - moved));
         side = std::max(side, fabsf(s.Left()));
      }
      Check(walks ? "a push up while he walks: degrees moved, less than 1.2" : "a push up on the chest: degrees moved, less than 1.2",
            1.2f - (moved - before), 0.0f);
      Check("  and back again in the next 4 s", back, walks ? 0.3f : 0.02f);
      Check("  and to the side", side, walks ? 0.35f : 0.12f);
   }
   {
      Sim s(Still, 0.0f);
      s.yaw += 6.0f * AIM_DEG;
      s.Frames(0.1f);                        // on its way to him
      const float left = s.Left();
      s.Frames(0.15f, -0.6f, 0.0f);          // the player wants to go left
      const float then = s.Left();
      s.Frames(2.0f);
      Check("a push away while the sight goes to him: degrees still to him", left - then, 0.0f);
      Check("  and after letting go", fabsf(s.Left() - then), 0.02f);
   }
   for (float stick : {1.0f, 0.5f, 0.25f})
      for (int walks = 0; walks < 2; walks++)
      {
         // the stick pushes against the way he walks
         Sim s(walks ? Across : Still, 0.0f), plain(walks ? Across : Still, 0.0f);
         s.Frames(1.0f);
         plain.tune.strength = 0.0f;
         plain.Ready();
         plain.t = s.t;
         plain.yaw = s.yaw;
         plain.pitch = s.pitch;
         int n = 0, m = 0;
         while (n < 600 && s.Frame(stick, 0.0f))
            n++;
         while (m < 600 && plain.Off() < s.Off())
         {
            plain.Frame(stick, 0.0f);
            m++;
         }
         char what[80];
         snprintf(what, sizeof what, "seconds the stick at %.2f needs more to leave him%s", stick, walks ? ", he walks" : "");
         Check(what, (n - m) * kStep, stick == 1.0f ? 0.05f : stick == 0.5f ? 0.1f : 0.3f);
         const float there = s.yaw;
         s.Frames(2.0f);
         Check("  and then the view turns by itself: degrees", fabsf(s.yaw - there) / AIM_DEG, 0.0f);
      }
   {
      // moved to him with the stick, quickly
      Sim s(Still, 0.0f);
      s.yaw += 12.0f * AIM_DEG;
      s.Ready();
      int n = 0;
      while (n++ < 600 && s.Left() > 1.5f)
         s.Frame(0.8f, 0.0f);
      s.Frames(0.6f);
      Check("moved to him and let go: degrees from his chest after 0.6 s", s.Off(), 0.12f);
   }
   {
      // slowly to his head: that is meant
      Sim s(Still, 0.0f);
      s.yaw += 6.0f * AIM_DEG;
      s.pitch += 2.4f * AIM_DEG;
      s.Ready();
      int n = 0;
      while (n++ < 900 && s.Left() > 0.2f)
         s.Frame(0.2f, 0.0f);
      const float up = s.Up();
      s.Frames(2.0f);
      Check("moved slowly to his head: degrees it goes down after that", fabsf(s.Up() - up), 0.02f);
   }
   {
      // he walks through the sight of a player who does nothing
      Sim s(Across, 0.0f);
      s.yaw = 0.0f;
      s.Ready();
      s.Frames(7.0f);
      Check("he walks through the sight, the stick rests: degrees turned", fabsf(s.yaw) / AIM_DEG, 0.0f);
   }

   // only the stick moves the sight to another place on him
   for (int head = 0; head < 2; head++)
   {
      Sim s(Still, 0.0f, 20.0f);             // five feet away
      s.Frames(1.0f);
      if (head)
         s.Frames(0.5f, 0.0f, -0.6f);
      const float up = s.Up(), left = s.Left();
      for (int i = 0; i < 10; i++)
         s.Blow();
      Check(head ? "  with the sight put higher before" : "ten blows by his sword: degrees the sight has moved on him",
            fabsf(s.Up() - up) + fabsf(s.Left() - left), 0.05f);
   }
   {
      Sim s(Dodge, 0.0f, 18.0f);
      s.Frames(1.16f);
      const float behind = s.Off();
      s.Frames(1.0f);
      Check("a quick step to the side, seven feet away: degrees behind, over 2", 2.0f - behind, 0.0f);
      Check("  and a second later", s.Off(), 1.0f);
   }
   {
      Sim s(Still, 0.0f);
      s.Frames(1.0f);
      s.yaw += 20.0f * AIM_DEG;              // thrown round by the engine
      const float there = s.yaw;
      s.Frames(2.0f);
      Check("something turns the view by 20 degrees: degrees it goes back", fabsf(s.yaw - there) / AIM_DEG, 0.0f);
   }
   {
      Sim s(Still, 0.0f);
      s.tune.strength = 0.0f;
      s.yaw += 2.0f * AIM_DEG;
      const float before = s.yaw;
      s.Frames(1.0f);
      Check("strength 0 leaves the view alone: degrees turned", fabsf(s.yaw - before) / AIM_DEG, 0.0f);
   }

   // arrows
   Check("arrow at a still guard: feet beside the point meant", Shots(Still, 0.0f, 3.0f, true), 0.03f);
   Check("he walks across", Shots(Across, 0.0f, 7.0f, true), 0.2f);
   Check("he comes nearer", Shots(Towards, 0.0f, 12.0f, true), 0.3f);
   Check("he runs across", Shots(Run, 0.0f, 3.5f, true), 0.3f);
   Check("he goes in a circle", Shots(Circle, 0.0f, 12.0f, true), 0.2f);
   Check("he turns back now and then", Shots(Turns, 0.0f, 12.0f, true), 0.9f);
   for (float up : {-1.2f, 0.0f, 1.0f})
   {
      // feet above the chest: hips, chest, head
      Sim s(Still, 0.0f);
      s.Frames(1.0f);
      while (up && fabsf(s.Up()) < atanf(fabsf(up) / 25.0f) / AIM_DEG)
         s.Frame(0.0f, up > 0.0f ? -0.1f : 0.1f);
      float height;
      const float miss = s.Shoot(true, &height);
      char what[80];
      snprintf(what, sizeof what, "the sight %.1f feet above his chest: feet the arrow is beside it", up);
      Check(what, miss + fabsf(height - kChest - up), 0.12f);
   }
   {
      Sim s(Still, 0.0f);
      s.Ready();
      s.yaw += 6.5f * AIM_DEG;
      float height;
      s.Shoot(true, &height);
      Check("4 degrees beside him an arrow is not turned", height, -99.0f);
   }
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
