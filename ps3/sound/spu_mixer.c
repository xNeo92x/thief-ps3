// Mixer for the engine's sounds, runs on an SPU.
//
// It sleeps until the PPU signals the address of a job (mix.h), mixes one block
// of 256 frames straight into the buffer of the audio port and writes back how
// far every sound has got.
#include <math.h>
#include <string.h>
#include <spu_intrinsics.h>
#include <spu_mfcio.h>
#include <sys/spu_thread.h>

#include "mix.h"

#define PHASE_BITS 8
#define PHASES (1 << PHASE_BITS)
#define FRACTION_BITS 20
#define MAX_STEP 4 // frames per output frame

#define WINDOW_FRAMES (MIX_FRAMES * MAX_STEP + 32)

static sMixJob s_job;
static float s_mix[2][MIX_FRAMES] __attribute__((aligned(16)));
static float s_send[MIX_FRAMES] __attribute__((aligned(16)));
static float s_out[MIX_FRAMES * 2] __attribute__((aligned(128)));
static float s_window[2][WINDOW_FRAMES] __attribute__((aligned(16)));
static float s_resampled[2][MIX_FRAMES] __attribute__((aligned(16)));
static unsigned char s_raw[WINDOW_FRAMES * 4 + 512] __attribute__((aligned(128)));
// The interpolation filter: windowed sinc, one row per phase.
static vec_float4 s_filter[PHASES + 1][MIX_TAPS / 4];
static unsigned s_done[4] __attribute__((aligned(16)));

// ---- DMA -----------------------------------------------------------------------

static void Wait(unsigned tag)
{
   mfc_write_tag_mask(1 << tag);
   mfc_read_tag_status_all();
}

static void Get(void *local, unsigned address, unsigned size, unsigned tag)
{
   char *to = (char *)local;
   while (size)
   {
      const unsigned part = size > 16384 ? 16384 : size;
      mfc_get(to, address, part, tag, 0, 0);
      to += part;
      address += part;
      size -= part;
   }
}

// ---- Interpolation filter --------------------------------------------------------

static double Bessel0(double x)
{
   double sum = 1.0, term = 1.0;
   int i;
   for (i = 1; i < 25; ++i)
   {
      term *= (x / (2.0 * i)) * (x / (2.0 * i));
      sum += term;
   }
   return sum;
}

static void MakeFilter(void)
{
   const double pi = 3.14159265358979323846;
   const double beta = 6.0, cutoff = 0.92;
   int phase, tap;
   for (phase = 0; phase <= PHASES; ++phase)
   {
      float *row = (float *)s_filter[phase];
      const double offset = (double)phase / PHASES;
      double sum = 0.0;
      double value[MIX_TAPS];
      for (tap = 0; tap < MIX_TAPS; ++tap)
      {
         const double x = (double)(tap - MIX_HISTORY) - offset;
         const double w = x / (MIX_TAPS / 2);
         const double window = w * w < 1.0 ? Bessel0(beta * sqrt(1.0 - w * w)) / Bessel0(beta) : 0.0;
         const double angle = pi * cutoff * x;
         value[tap] = (angle * angle < 1e-12 ? 1.0 : sin(angle) / angle) * window;
         sum += value[tap];
      }
      for (tap = 0; tap < MIX_TAPS; ++tap)
         row[tap] = (float)(value[tap] / sum);
   }
}

// ---- Reading the samples -----------------------------------------------------------

// Converts "count" frames, which start at byte "at" of s_raw, to floats.
static void Convert(const sMixVoice *voice, unsigned at, unsigned to, unsigned count)
{
   const unsigned char *raw = s_raw + at;
   unsigned i;
   if (voice->flags & MIX_8BIT)
   {
      if (voice->flags & MIX_STEREO)
         for (i = 0; i < count; ++i)
         {
            s_window[0][to + i] = (float)((int)raw[i * 2] - 128) * (1.0f / 128.0f);
            s_window[1][to + i] = (float)((int)raw[i * 2 + 1] - 128) * (1.0f / 128.0f);
         }
      else
         for (i = 0; i < count; ++i)
            s_window[0][to + i] = (float)((int)raw[i] - 128) * (1.0f / 128.0f);
   }
   else
   {
      const short *samples = (const short *)raw;
      if (voice->flags & MIX_STEREO)
         for (i = 0; i < count; ++i)
         {
            s_window[0][to + i] = (float)samples[i * 2] * (1.0f / 32768.0f);
            s_window[1][to + i] = (float)samples[i * 2 + 1] * (1.0f / 32768.0f);
         }
      else
         for (i = 0; i < count; ++i)
            s_window[0][to + i] = (float)samples[i] * (1.0f / 32768.0f);
   }
}

// Fills the window with "count" frames from position - MIX_HISTORY on.
static void ReadWindow(const sMixVoice *voice, unsigned count)
{
   const unsigned frame_bytes = ((voice->flags & MIX_8BIT) ? 1 : 2) * ((voice->flags & MIX_STEREO) ? 2 : 1);
   unsigned to = 0;
   int from = (int)voice->position - MIX_HISTORY;
   int valid = (int)voice->filled + MIX_HISTORY; // frames from "from" on that exist

   if (!(voice->flags & MIX_BEFORE))
   {
      // Nothing came before the first frame.
      memset(s_window[0], 0, MIX_HISTORY * sizeof(float));
      memset(s_window[1], 0, MIX_HISTORY * sizeof(float));
      to = MIX_HISTORY;
      from += MIX_HISTORY;
      valid -= MIX_HISTORY;
   }
   if (from < 0)
   {
      if (voice->flags & MIX_WRAP)
         from += (int)voice->frames;
      if (from < 0)
      {
         while (from < 0 && to < count)
         {
            s_window[0][to] = s_window[1][to] = 0.0f;
            ++to;
            ++from;
            --valid;
         }
      }
   }
   while (to < count && valid > 0)
   {
      unsigned part = count - to;
      unsigned start, first, bytes;
      if ((unsigned)from >= voice->frames)
      {
         if (!(voice->flags & MIX_WRAP) || !voice->frames)
            break;
         from = (int)((unsigned)from % voice->frames);
      }
      if (part > voice->frames - (unsigned)from)
         part = voice->frames - (unsigned)from;
      if (part > (unsigned)valid)
         part = (unsigned)valid;
      start = voice->data + (unsigned)from * frame_bytes;
      first = start & ~127u;
      bytes = (start + part * frame_bytes - first + 127) & ~127u;
      Get(s_raw, first, bytes, 1);
      Wait(1);
      Convert(voice, start - first, to, part);
      to += part;
      from += (int)part;
      valid -= (int)part;
   }
   if (to < count)
   {
      memset(&s_window[0][to], 0, (count - to) * sizeof(float));
      memset(&s_window[1][to], 0, (count - to) * sizeof(float));
   }
}

// ---- Resampling ----------------------------------------------------------------------

static inline vec_float4 LoadUnaligned(const float *from)
{
   const vec_float4 *at = (const vec_float4 *)((unsigned)from & ~15u);
   const unsigned shift = (unsigned)from & 15u;
   const vec_uchar16 a = (vec_uchar16)at[0], b = (vec_uchar16)at[1];
   return (vec_float4)spu_or(spu_slqwbyte(a, shift), spu_rlmaskqwbyte(b, (int)shift - 16));
}

static void Resample(int channel, unsigned fraction, unsigned step)
{
   const float *window = s_window[channel];
   float *out = s_resampled[channel];
   unsigned position = fraction;
   unsigned i;
   if (step == (1u << FRACTION_BITS) && !fraction)
   {
      memcpy(out, window + MIX_HISTORY, MIX_FRAMES * sizeof(float));
      return;
   }
   for (i = 0; i < MIX_FRAMES; ++i)
   {
      const float *from = window + (position >> FRACTION_BITS);
      const unsigned part = position & ((1u << FRACTION_BITS) - 1);
      const unsigned phase = part >> (FRACTION_BITS - PHASE_BITS);
      const float between = (float)(int)(part & ((1u << (FRACTION_BITS - PHASE_BITS)) - 1)) *
         (1.0f / (1 << (FRACTION_BITS - PHASE_BITS)));
      const vec_float4 t = spu_splats(between);
      const vec_float4 *row = s_filter[phase];
      const vec_float4 c0 = spu_madd(t, spu_sub(row[2], row[0]), row[0]);
      const vec_float4 c1 = spu_madd(t, spu_sub(row[3], row[1]), row[1]);
      vec_float4 sum = spu_mul(LoadUnaligned(from), c0);
      sum = spu_madd(LoadUnaligned(from + 4), c1, sum);
      sum = spu_add(sum, spu_rlqwbyte(sum, 8));
      sum = spu_add(sum, spu_rlqwbyte(sum, 4));
      out[i] = spu_extract(sum, 0);
      position += step;
   }
}

// One-pole low-pass, its coefficient runs from one value to the other.
static void Lowpass(float *samples, float from, float to, float *state)
{
   const float change = (to - from) * (1.0f / MIX_FRAMES);
   float value = *state;
   int i;
   for (i = 0; i < MIX_FRAMES; ++i)
   {
      from += change;
      value += (samples[i] - value) * from;
      samples[i] = value;
   }
   // Nothing slower than normal numbers here, but -0 or tiny rests are of no use.
   *state = value < 1e-15f && value > -1e-15f ? 0.0f : value;
}

static void AddTo(float *mix, const float *samples, const float *gain)
{
   const float change = (gain[1] - gain[0]) * (1.0f / MIX_FRAMES);
   const vec_float4 ramp = {1.0f, 2.0f, 3.0f, 4.0f};
   const vec_float4 more = spu_splats(change * 4.0f);
   vec_float4 now = spu_madd(ramp, spu_splats(change), spu_splats(gain[0]));
   const vec_float4 *in = (const vec_float4 *)samples;
   vec_float4 *out = (vec_float4 *)mix;
   int i;
   if (gain[0] == 0.0f && gain[1] == 0.0f)
      return;
   for (i = 0; i < MIX_FRAMES / 4; ++i)
   {
      out[i] = spu_madd(in[i], now, out[i]);
      now = spu_add(now, more);
   }
}

static void MixVoice(sMixVoice *voice)
{
   const unsigned step = voice->step > (MAX_STEP << FRACTION_BITS) ? (MAX_STEP << FRACTION_BITS) : voice->step;
   const unsigned fraction = voice->fraction >> (32 - FRACTION_BITS);
   const unsigned last = fraction + step * (MIX_FRAMES - 1);
   const unsigned count = (last >> FRACTION_BITS) + MIX_TAPS + 1;
   const int stereo = (voice->flags & MIX_STEREO) != 0;
   const int muffled = voice->lowpass[0] < 1.0f || voice->lowpass[1] < 1.0f;
   unsigned long long end;
   unsigned moved;

   ReadWindow(voice, count);
   Resample(0, fraction, step);
   if (stereo)
      Resample(1, fraction, step);
   if (muffled)
   {
      Lowpass(s_resampled[0], voice->lowpass[0], voice->lowpass[1], &voice->state[0]);
      if (stereo)
         Lowpass(s_resampled[1], voice->lowpass[0], voice->lowpass[1], &voice->state[1]);
   }
   else
   {
      voice->state[0] = s_resampled[0][MIX_FRAMES - 1];
      voice->state[1] = s_resampled[1][MIX_FRAMES - 1];
   }
   AddTo(s_mix[0], s_resampled[0], voice->left);
   AddTo(s_mix[1], s_resampled[stereo], voice->right);
   AddTo(s_send, s_resampled[0], voice->wet);

   end = ((unsigned long long)step * MIX_FRAMES << (32 - FRACTION_BITS)) + voice->fraction;
   moved = (unsigned)(end >> 32);
   voice->fraction = (unsigned)end;
   voice->played = moved;
}

// ---- Reverb ------------------------------------------------------------------------

#include "spu_reverb.h"

// ---- Output --------------------------------------------------------------------------

// Straight up to 0.75, above it bends towards 1 instead of clipping.
static void Finish(sMixJob *job)
{
   const float change = (job->master[1] - job->master[0]) * (1.0f / MIX_FRAMES);
   const vec_float4 ramp = {1.0f, 2.0f, 3.0f, 4.0f};
   const vec_float4 more = spu_splats(change * 4.0f);
   const vec_float4 knee = spu_splats(0.75f);
   const vec_float4 one = spu_splats(1.0f);
   const vec_uint4 sign = spu_splats(0x80000000u);
   const vec_uchar16 low = {0, 1, 2, 3, 16, 17, 18, 19, 4, 5, 6, 7, 20, 21, 22, 23};
   const vec_uchar16 high = {8, 9, 10, 11, 24, 25, 26, 27, 12, 13, 14, 15, 28, 29, 30, 31};
   vec_float4 now = spu_madd(ramp, spu_splats(change), spu_splats(job->master[0]));
   vec_float4 peak = spu_splats(0.0f);
   vec_float4 *out = (vec_float4 *)s_out;
   int i, channel;
   for (i = 0; i < MIX_FRAMES / 4; ++i)
   {
      vec_float4 value[2];
      for (channel = 0; channel < 2; ++channel)
      {
         const vec_float4 x = spu_mul(((vec_float4 *)s_mix[channel])[i], now);
         const vec_float4 size = (vec_float4)spu_andc((vec_uint4)x, sign);
         // over = (size - 0.75) / 0.25; bent = 0.75 + 0.25 * over / (1 + over)
         const vec_float4 over = spu_mul(spu_sub(size, knee), spu_splats(4.0f));
         const vec_float4 below = spu_add(one, over);
         vec_float4 inverse = spu_re(below);
         vec_float4 bent;
         inverse = spu_mul(spu_nmsub(below, inverse, spu_splats(2.0f)), inverse);
         bent = spu_madd(spu_mul(over, inverse), spu_splats(0.25f), knee);
         peak = spu_sel(peak, size, spu_cmpgt(size, peak));
         bent = spu_sel(size, bent, spu_cmpgt(size, knee));
         value[channel] = (vec_float4)spu_or((vec_uint4)bent, spu_and((vec_uint4)x, sign));
      }
      out[i * 2] = spu_shuffle(value[0], value[1], low);
      out[i * 2 + 1] = spu_shuffle(value[0], value[1], high);
      now = spu_add(now, more);
   }
   {
      const float *p = (const float *)&peak;
      float most = 0.0f;
      for (i = 0; i < 4; ++i)
         if (p[i] > most)
            most = p[i];
      job->peak = most;
   }
}

int main(unsigned long long unused1, unsigned long long unused2, unsigned long long unused3, unsigned long long unused4)
{
   (void)unused1;
   (void)unused2;
   (void)unused3;
   (void)unused4;
   MakeFilter();
   ReverbInit();
   spu_writech(SPU_WrDec, 0x7fffffff);
   for (;;)
   {
      const unsigned address = spu_read_signal1();
      unsigned i, start, size;
      if (address == MIX_QUIT)
         break;
      start = spu_readch(SPU_RdDec);
      Get(&s_job, address, 128, 0);
      Wait(0);
      size = s_job.voices * sizeof(sMixVoice);
      size = (size + 127) & ~127u;
      if (size)
      {
         Get(s_job.voice, address + __builtin_offsetof(sMixJob, voice), size, 0);
         Wait(0);
      }
      memset(s_mix, 0, sizeof(s_mix));
      memset(s_send, 0, sizeof(s_send));
      for (i = 0; i < s_job.voices; ++i)
         MixVoice(&s_job.voice[i]);
      Reverb(&s_job.reverb);
      Finish(&s_job);
      mfc_put(s_out, s_job.output, sizeof(s_out), 2, 0, 0);
      if (size)
         mfc_put(s_job.voice, address + __builtin_offsetof(sMixJob, voice), size, 2, 0, 0);
      s_job.time = start - spu_readch(SPU_RdDec);
      mfc_put(&s_job, address, 128, 2, 0, 0);
      // Only now, after everything before it.
      s_done[0] = s_done[1] = s_done[2] = s_done[3] = s_job.sequence;
      mfc_putb((char *)s_done + (s_job.done & 15), s_job.done, 4, 2, 0, 0);
      Wait(2);
   }
   spu_thread_exit(0);
   return 0;
}
