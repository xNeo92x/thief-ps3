// Reverb of the mixer: four allpass filters spread the input, eight delay
// lines feed each other. All lines are longer than a block, so every line is
// worked on 256 frames at a time. Included by spu_mixer.c.

#define REVERB_LINES 8
#define REVERB_PASSES 4
#define REVERB_LINE_MAX 3072
#define REVERB_PASS_MAX 1024
#define REVERB_WAIT_MAX 1024 // delay before the reverb starts

static const unsigned kLine[REVERB_LINES] = {1433, 1601, 1867, 2053, 2251, 2399, 2617, 2797};
static const unsigned kPass[REVERB_PASSES] = {229, 173, 613, 449};
#define REVERB_WAIT 864

static float s_line[REVERB_LINES][REVERB_LINE_MAX] __attribute__((aligned(16)));
static float s_pass[REVERB_PASSES][REVERB_PASS_MAX];
static float s_wait[REVERB_WAIT_MAX];
static float s_read[REVERB_LINES][MIX_FRAMES] __attribute__((aligned(16)));

static struct
{
   unsigned change;
   unsigned line_at[REVERB_LINES];
   unsigned pass_at[REVERB_PASSES];
   unsigned wait_at;
   float gain[REVERB_LINES];   // of one round through a line
   float damp[REVERB_LINES];   // of its low-pass filter
   float state[REVERB_LINES];
   float spread;               // of the allpass filters
   float high;                 // share of the high frequencies in the input
   float high_state;
   float level, level_wanted;
   int silent;
} s_reverb;

static void ReverbInit(void)
{
   memset(&s_reverb, 0, sizeof(s_reverb));
   s_reverb.change = ~0u;
   s_reverb.silent = 1;
}

static void ReverbSettings(const sMixReverb *settings)
{
   const float decay = settings->decay > 0.05f ? settings->decay : 0.05f;
   const float high = settings->decay_high > 0.05f ? settings->decay_high : 0.05f;
   float energy = 0.0f;
   int i;
   for (i = 0; i < REVERB_LINES; ++i)
   {
      const float seconds = (float)kLine[i] / 48000.0f;
      const float low_gain = expf(-6.9077553f * seconds / decay);
      float high_gain = expf(-6.9077553f * seconds / (decay * high));
      float ratio;
      if (high_gain > low_gain)
         high_gain = low_gain;
      ratio = high_gain / low_gain;
      s_reverb.gain[i] = low_gain;
      s_reverb.damp[i] = (1.0f - ratio) / (1.0f + ratio);
      energy += low_gain * low_gain;
   }
   energy /= REVERB_LINES;
   s_reverb.spread = 0.7f * sqrtf(settings->diffusion);
   s_reverb.high = settings->gain_high;
   // The same loudness for short and long rooms.
   s_reverb.level_wanted = settings->gain * sqrtf(1.0f - energy);
}

static void ReverbClear(void)
{
   memset(s_line, 0, sizeof(s_line));
   memset(s_pass, 0, sizeof(s_pass));
   memset(s_wait, 0, sizeof(s_wait));
   memset(s_reverb.state, 0, sizeof(s_reverb.state));
   s_reverb.high_state = 0.0f;
}

static void Reverb(const sMixReverb *settings)
{
   static float input[MIX_FRAMES] __attribute__((aligned(16)));
   int i, n;
   if (settings->change != s_reverb.change)
   {
      s_reverb.change = settings->change;
      ReverbSettings(settings);
   }
   if (s_reverb.level == 0.0f && s_reverb.level_wanted == 0.0f)
   {
      s_reverb.silent = 1;
      return;
   }
   if (s_reverb.silent)
   {
      s_reverb.silent = 0;
      ReverbClear();
   }

   // Input: delayed, high frequencies lowered, spread out.
   {
      float state = s_reverb.high_state;
      unsigned at = s_reverb.wait_at;
      for (n = 0; n < MIX_FRAMES; ++n)
      {
         const float x = s_wait[(at - REVERB_WAIT) & (REVERB_WAIT_MAX - 1)];
         s_wait[at & (REVERB_WAIT_MAX - 1)] = s_send[n];
         ++at;
         state += (x - state) * 0.48f; // one pole at 5 kHz
         input[n] = state + (x - state) * s_reverb.high;
      }
      s_reverb.wait_at = at;
      s_reverb.high_state = state;
   }
   for (i = 0; i < REVERB_PASSES; ++i)
   {
      float *memory = s_pass[i];
      const float k = s_reverb.spread;
      unsigned at = s_reverb.pass_at[i];
      const unsigned delay = kPass[i];
      for (n = 0; n < MIX_FRAMES; ++n)
      {
         const float old = memory[(at - delay) & (REVERB_PASS_MAX - 1)];
         const float in = input[n] + old * k;
         memory[at & (REVERB_PASS_MAX - 1)] = in;
         input[n] = old - in * k;
         ++at;
      }
      s_reverb.pass_at[i] = at;
   }

   // What comes out of the lines, weaker and duller with every round.
   for (i = 0; i < REVERB_LINES; ++i)
   {
      const float gain = s_reverb.gain[i], damp = s_reverb.damp[i];
      const float *memory = s_line[i];
      float state = s_reverb.state[i];
      unsigned from = s_reverb.line_at[i] + REVERB_LINE_MAX - kLine[i];
      if (from >= REVERB_LINE_MAX)
         from -= REVERB_LINE_MAX;
      for (n = 0; n < MIX_FRAMES; ++n)
      {
         const float x = memory[from];
         if (++from == REVERB_LINE_MAX)
            from = 0;
         state = x + (state - x) * damp;
         s_read[i][n] = state * gain;
      }
      s_reverb.state[i] = state < 1e-15f && state > -1e-15f ? 0.0f : state;
   }

   // To both ears, and mixed back into the lines (Householder matrix).
   {
      const float change = (s_reverb.level_wanted - s_reverb.level) * (1.0f / MIX_FRAMES);
      const vec_float4 ramp = {1.0f, 2.0f, 3.0f, 4.0f};
      const vec_float4 more = spu_splats(change * 4.0f);
      vec_float4 now = spu_madd(ramp, spu_splats(change), spu_splats(s_reverb.level));
      const vec_float4 share = spu_splats(-2.0f / REVERB_LINES);
      for (n = 0; n < MIX_FRAMES / 4; ++n)
      {
         vec_float4 line[REVERB_LINES];
         vec_float4 even, odd, back;
         const vec_float4 in = ((vec_float4 *)input)[n];
         for (i = 0; i < REVERB_LINES; ++i)
            line[i] = ((vec_float4 *)s_read[i])[n];
         even = spu_add(spu_sub(line[0], line[2]), spu_sub(line[4], line[6]));
         odd = spu_add(spu_sub(line[1], line[3]), spu_sub(line[5], line[7]));
         ((vec_float4 *)s_mix[0])[n] = spu_madd(even, now, ((vec_float4 *)s_mix[0])[n]);
         ((vec_float4 *)s_mix[1])[n] = spu_madd(odd, now, ((vec_float4 *)s_mix[1])[n]);
         now = spu_add(now, more);
         back = spu_add(spu_add(spu_add(line[0], line[1]), spu_add(line[2], line[3])),
            spu_add(spu_add(line[4], line[5]), spu_add(line[6], line[7])));
         back = spu_madd(back, share, spu_mul(in, spu_splats(0.35355339f)));
         for (i = 0; i < REVERB_LINES; ++i)
            ((vec_float4 *)s_read[i])[n] = spu_add(line[i], back);
      }
      s_reverb.level = s_reverb.level_wanted;
   }
   for (i = 0; i < REVERB_LINES; ++i)
   {
      float *memory = s_line[i];
      unsigned to = s_reverb.line_at[i];
      for (n = 0; n < MIX_FRAMES; ++n)
      {
         memory[to] = s_read[i][n];
         if (++to == REVERB_LINE_MAX)
            to = 0;
      }
      s_reverb.line_at[i] = to;
   }
}
