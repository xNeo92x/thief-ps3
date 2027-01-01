// Flames, smoke, sparks and drops. The engine moves the particles; here they become
// entries of 16 bytes each, and the RSX turns these into squares on the screen.
#include <ps3_model.h>
#include <ps3_mesh.h>
#include <ps3_particles.h>

#include <string.h>

#include <lg.h>
#include <r3d.h>
#include <matrix.h>
#include <palmgr.h>

// A linear function of a particle's time, in 1/65536.
typedef struct
{
   int64_t start, step;
} sRamp;

static uint Evaluate(const sRamp *ramp, fix time)
{
   return (uint)((ramp->start + ramp->step * time) >> 16) & 255;
}

// From one color of the palette at one time to another color at another time.
static void SetRamps(sRamp ramps[3], uchar from, fix fromTime, uchar to, fix toTime)
{
   const uchar *colors = palmgr_get_pal(0);
   int i;
   if (toTime == fromTime)
      toTime = fromTime - 1;
   for (i = 0; i < 3; ++i)
   {
      ramps[i].step = ((int64_t)(colors[to * 3 + i] - colors[from * 3 + i]) * 65536) / (toTime - fromTime);
      ramps[i].start = ((int64_t)colors[from * 3 + i] << 16) + 32768 - ramps[i].step * fromTime;
   }
}

BOOL Ps3ParticlesDraw(const ParticleGroup *pg, const mxs_trans *place)
{
   const mxs_vector *from = pg->shared_list ? *(mxs_vector **)pg->pl.location : pg->pl.location;
   const fix *times = pg->pl.time_info;
   const int n = pg->pl.n;
   const BOOL square = pg->render_type == PRT_SINGLE_COLOR_SQUARE;
   const BOOL fading = !square && times && pg->fade_time > 0;
   sPs3SpriteGroup group;
   sPs3MeshState state;
   sPs3Sprite *to;
   float color[3];
   uint rgb;
   int i;
   if ((!square && pg->render_type != PRT_SINGLE_COLOR_DISK) || pg->free_locs || pg->zsort || !Ps3ModelGetState(&state))
      return FALSE;
   if (n <= 0 || !from)
      return TRUE;
   to = Ps3MeshAllocSprites(n);
   if (!to)
      return FALSE;

   memset(&group, 0, sizeof(group));
   if (place)
      Ps3ModelSetRows(group.rows, place);
   else
      group.rows[0][0] = group.rows[1][1] = group.rows[2][2] = 1.0f;
   group.size = r3_get_hsize(1.0, pg->size);
   group.smallest = square ? 0.5f : 1.1f;
   group.alpha = 255.0f / 240.0f; // the brightest of the engine's 16 discs
   group.square = square;
   Ps3ModelGetColor(pg->render_datum, color);
   rgb = (uint)(color[0] * 255.0f) << 24 | (uint)(color[1] * 255.0f) << 16 | (uint)(color[2] * 255.0f) << 8;

   if (!fading)
      for (i = 0; i < n; ++i)
      {
         memcpy(to[i].place, &from[i], sizeof(to[i].place));
         to[i].color = rgb | pg->ca;
      }
   else
   {
      const fix fade = pg->fade_time;
      const int64_t slope = ((int64_t)pg->ca << 32) / fade;
      const BOOL colored = (pg->cg || pg->cb) && pg->launch;
      sRamp ramps[2][3];
      fix first = 0, second = 0;
      if (colored)
      {
         first = pg->launch->time_range[0];
         if (pg->cg && pg->cb)
         {
            second = (uint)first / 2;
            SetRamps(ramps[1], pg->cg, second, pg->cb, 0);
         }
         SetRamps(ramps[0], pg->cr, first, pg->cg, second);
      }
      for (i = 0; i < n; ++i)
      {
         fix time = times[i] > 0 ? times[i] : 0;
         const uint alpha = time < fade ? (uint)(slope * time >> 32) : pg->ca;
         memcpy(to[i].place, &from[i], sizeof(to[i].place));
         if (colored)
         {
            const sRamp *ramp;
            time = time < first ? time : first;
            ramp = ramps[time < second];
            rgb = Evaluate(&ramp[0], time) << 24 | Evaluate(&ramp[1], time) << 16 | Evaluate(&ramp[2], time) << 8;
         }
         to[i].color = rgb | alpha;
      }
   }
   return Ps3MeshDrawSprites(&state, &group, n);
}
