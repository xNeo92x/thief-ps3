#include "sound_out.h"

#include "mix.h"

#include <ps3_base.h>
#include <ps3_thread.h>

#include <malloc.h>
#include <string.h>

#include <ppu-lv2.h>
#include <audio/audio.h>
#include <sys/event_queue.h>
#include <sys/spu.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sysmodule/sysmodule.h>

extern "C" const u8 spu_mixer_elf[];

namespace sound
{

struct sVoice
{
   sVoice *next;
   u8 *samples;
   u32 frames;       // length of the buffer
   u32 frameBytes;
   u32 flags;        // MIX_STEREO, MIX_8BIT
   bool ring;
   bool loop;
   bool playing;
   bool audible;     // was part of the last block, "now" are its gains
   bool dead;
   u32 job;          // sequence number of the last job that reads the samples
   u32 generation;   // results of jobs from before a new position are ignored
   u32 position;     // frame in the buffer
   u32 fraction;     // and 1/2^32 frames
   u32 step;         // frames per frame of the output, 12.20
   u64 written;      // ring: all frames written
   u64 played;       // all frames played
   sMix now;         // at the end of the last block
   sMix wanted;
   float state[2];   // of the low-pass filter
};

namespace
{

constexpr u32 kRate = 48000;
constexpr u32 kBlocks = AUDIO_BLOCK_8;
// Blocks between the one the system reads and the one that is mixed: two times
// 5.3 ms for the feeding thread and the SPU.
constexpr u32 kAhead = 2;
constexpr u32 kBlockBytes = MIX_FRAMES * 2 * sizeof(float);
constexpr u32 kEndless = 0x40000000;
// Frames before the position that the filter still reads.
constexpr u32 kRingGap = 8;
constexpr int kThreadPriority = 300; // the engine runs at 1001
constexpr u32 kSpuPriority = 100;

const sMix kSilence = {0.0f, 0.0f, 0.0f, 1.0f};

// A job and what the PPU has to remember about it.
struct sJob
{
   sMixJob *mix;
   u32 block;      // of the audio port
   u32 count;
   sVoice *voice[MIX_VOICES];
   u32 generation[MIX_VOICES];
   bool leaving[MIX_VOICES]; // fades out, its position does not count
};

ps3::cLock s_lock(false); // voices, reverb and statistics
sVoice *s_voices;
sVoice *s_garbage;        // for Collect()
bool s_running;
float s_level = 1.0f;
volatile bool s_quit;
bool s_paused;

sJob s_job[2];
u32 s_sequence;           // of the last job
bool s_pending;           // its results have not been collected
volatile u32 *s_done;     // written by the SPU
sMixReverb s_reverb;

u32 s_port;
sys_event_queue_t s_queue;
sys_ipc_key_t s_queueKey;
volatile u64 *s_readIndex;
u8 *s_output;
u32 s_block;              // block of the last job

sysSpuImage s_image;
sys_spu_group_t s_group;
sys_spu_thread_t s_spu;
u64 s_thread;

struct sCounters
{
   u32 blocks, late, skipped, empty, voices, voicesMax;
   u64 spuTicks, spuMaxTicks, ppuTicks;
   float peak;
};
sCounters s_counters;

float *s_record;
u32 s_recordFrames;
volatile u32 s_recorded;

class cGuard
{
public:
   cGuard() { s_lock.Lock(); }
   ~cGuard() { s_lock.Unlock(); }
};

// Whether the SPU may still read the samples of the voice.
bool InUse(const sVoice *voice)
{
   return s_pending && voice->job == s_sequence;
}

// ---- Memory of the samples -----------------------------------------------------------

// Sounds are large and come and go all the time. In the heap, small blocks that
// stay got between them, the gaps soon fitted no sound any more, and it grew by
// 3.5 MB a minute. So they have memory of their own; the heap only takes what
// does not fit into it. For the thread of the game.
constexpr u32 kSampleMemory = 8 * 1024 * 1024;
constexpr u32 kRanges = 2 * MIX_VOICES;

struct sRange
{
   u32 start, end;
};
u8 *s_memory;
sRange s_range[kRanges];  // in use, ordered
u32 s_ranges;

u8 *AllocSamples(u32 size)
{
   u32 best = ~0u, start = 0, at = 0;
   for (u32 i = 0; i <= s_ranges; ++i) // the smallest gap that is large enough
   {
      const u32 from = i ? s_range[i - 1].end : 0;
      const u32 room = (i < s_ranges ? s_range[i].start : kSampleMemory) - from;
      if (room >= size && room < best)
      {
         best = room;
         start = from;
         at = i;
      }
   }
   if (!s_memory || best == ~0u || s_ranges == kRanges)
      return (u8 *)memalign(MIX_BUFFER_ALIGN, size);
   memmove(s_range + at + 1, s_range + at, (s_ranges - at) * sizeof(sRange));
   s_range[at] = {start, start + size};
   ++s_ranges;
   return s_memory + start;
}

void FreeSamples(u8 *samples)
{
   if (!s_memory || samples < s_memory || samples >= s_memory + kSampleMemory)
   {
      free(samples);
      return;
   }
   u32 at = 0;
   while (at < s_ranges && s_memory + s_range[at].start != samples)
      ++at;
   if (at == s_ranges)
      return;
   --s_ranges;
   memmove(s_range + at, s_range + at + 1, (s_ranges - at) * sizeof(sRange));
}

// ---- Feeding the SPU -----------------------------------------------------------------

// Takes over how far the voices of the last job have got.
void TakeResults(const sJob &job)
{
   for (u32 i = 0; i < job.count; ++i)
   {
      sVoice *voice = job.voice[i];
      const sMixVoice &result = job.mix->voice[i];
      if (job.leaving[i] || voice->generation != job.generation[i])
         continue;
      voice->state[0] = result.state[0];
      voice->state[1] = result.state[1];
      voice->fraction = result.fraction;
      u32 moved = result.played;
      if (moved >= result.filled)
      {
         // Everything there was has been played.
         moved = result.filled;
         voice->fraction = 0;
         if (!voice->ring)
         {
            voice->playing = false;
            voice->audible = false;
         }
      }
      voice->played += moved;
      voice->position += moved;
      if ((voice->ring || voice->loop) && voice->position >= voice->frames)
         voice->position %= voice->frames;
   }

   const sMixJob &mix = *job.mix;
   s_counters.voices += job.count;
   if (job.count > s_counters.voicesMax)
      s_counters.voicesMax = job.count;
   s_counters.spuTicks += mix.time;
   if (mix.time > s_counters.spuMaxTicks)
      s_counters.spuMaxTicks = mix.time;
   if (mix.peak > s_counters.peak)
      s_counters.peak = mix.peak;

   if (s_record && s_recorded < s_recordFrames)
   {
      const u32 left = s_recordFrames - s_recorded;
      const u32 frames = left < MIX_FRAMES ? left : MIX_FRAMES;
      memcpy(s_record + s_recorded * 2, s_output + job.block * kBlockBytes, frames * 2 * sizeof(float));
      s_recorded = s_recorded + frames;
   }
}

// Adds a voice to the job.
void Add(sJob &job, sVoice *voice, u32 filled, bool leaving)
{
   sMixVoice &out = job.mix->voice[job.count];
   job.voice[job.count] = voice;
   job.generation[job.count] = voice->generation;
   job.leaving[job.count] = leaving;
   ++job.count;

   const sMix wanted = leaving ? kSilence : voice->wanted;
   if (!voice->audible)
   {
      // A sound starts with its first sample as it is. In the middle it fades in.
      voice->now = voice->played == 0 && voice->position == 0 ? wanted : kSilence;
      voice->now.lowpass = wanted.lowpass;
      voice->state[0] = voice->state[1] = 0.0f;
   }
   out.data = (u32)(u64)voice->samples;
   out.frames = voice->frames;
   out.position = voice->position;
   out.fraction = voice->fraction;
   out.step = voice->step;
   out.filled = filled;
   out.flags = voice->flags | (voice->ring || voice->loop ? (u32)MIX_WRAP : 0) |
      (voice->played >= MIX_HISTORY ? (u32)MIX_BEFORE : 0);
   out.id = job.count;
   out.left[0] = voice->now.left;
   out.left[1] = wanted.left;
   out.right[0] = voice->now.right;
   out.right[1] = wanted.right;
   out.wet[0] = voice->now.wet;
   out.wet[1] = wanted.wet;
   out.lowpass[0] = voice->now.lowpass;
   out.lowpass[1] = leaving ? voice->now.lowpass : wanted.lowpass;
   out.state[0] = voice->state[0];
   out.state[1] = voice->state[1];
   out.played = 0;

   voice->now = wanted;
   voice->audible = !leaving;
   voice->job = s_sequence;
}

void Build(sJob &job)
{
   job.count = 0;
   for (sVoice **at = &s_voices; *at;)
   {
      sVoice *voice = *at;
      const bool playing = voice->playing && !voice->dead && !s_paused;
      const u32 filled = voice->ring ? (u32)(voice->written - voice->played) :
         voice->loop ? kEndless : voice->frames - voice->position;
      if (job.count < MIX_VOICES && filled && (playing || voice->audible))
         Add(job, voice, filled, !playing);
      else
      {
         if (playing && !filled)
            ++s_counters.empty;
         voice->audible = false;
      }
      if (voice->dead && !voice->audible && voice->job != s_sequence)
      {
         *at = voice->next;
         voice->next = s_garbage;
         s_garbage = voice;
         continue;
      }
      at = &voice->next;
   }
}

void NextBlock()
{
   const u32 read = (u32)*s_readIndex % kBlocks;
   if (s_pending)
   {
      // Normally finished for milliseconds.
      for (int i = 0; i < 20 && *s_done != s_sequence; ++i)
      {
         if (!i)
            ++s_counters.late;
         sysUsleep(100);
      }
      if (*s_done != s_sequence)
      {
         ++s_counters.skipped;
         return;
      }
      __sync_synchronize();
   }

   cGuard guard;
   if (s_pending)
      TakeResults(s_job[s_sequence & 1]);
   s_pending = false;

   u32 block = (s_block + 1) % kBlocks;
   const u32 ahead = (block + kBlocks - read) % kBlocks;
   if (ahead == 0 || ahead > kAhead)
      block = (read + kAhead) % kBlocks;
   s_block = block;

   ++s_sequence;
   sJob &job = s_job[s_sequence & 1];
   Build(job);
   job.block = block;
   sMixJob &mix = *job.mix;
   mix.voices = job.count;
   mix.output = (u32)(u64)(s_output + block * kBlockBytes);
   mix.sequence = s_sequence;
   mix.done = (u32)(u64)s_done;
   mix.master[0] = mix.master[1] = 1.0f;
   mix.reverb = s_reverb;
   __sync_synchronize();
   s_pending = true;
   sysSpuThreadWriteSignal(s_spu, 0, (u32)(u64)&mix);
   ++s_counters.blocks;
}

void Feed(void *)
{
   while (!s_quit)
   {
      sys_event_t event;
      if (sysEventQueueReceive(s_queue, &event, 100000) != 0)
         continue;
      if (s_quit)
         break;
      const u64 start = Ps3Ticks();
      NextBlock();
      s_counters.ppuTicks += Ps3Ticks() - start;
   }
   sysThreadExit(0);
}

// ---- Start and end ----------------------------------------------------------------------

bool StartSpu()
{
   sysSpuInitialize(6, 0); // fails if it has been done before
   s32 result;
   if ((result = sysSpuImageImport(&s_image, spu_mixer_elf, 0)) != 0)
   {
      Ps3Log("[sound] SPU program: %08x\n", result);
      return false;
   }
   sysSpuThreadGroupAttribute group;
   sysSpuThreadGroupAttributeInitialize(group);
   sysSpuThreadGroupAttributeName(group, "sound");
   sysSpuThreadAttribute thread;
   sysSpuThreadAttributeInitialize(thread);
   sysSpuThreadAttributeName(thread, "mixer");
   sysSpuThreadArgument arguments;
   sysSpuThreadArgumentInitialize(arguments);
   if ((result = sysSpuThreadGroupCreate(&s_group, 1, kSpuPriority, &group)) != 0 ||
       (result = sysSpuThreadInitialize(&s_spu, s_group, 0, &s_image, &thread, &arguments)) != 0 ||
       (result = sysSpuThreadSetConfiguration(s_spu, SPU_SIGNAL1_OVERWRITE | SPU_SIGNAL2_OVERWRITE)) != 0 ||
       (result = sysSpuThreadGroupStart(s_group)) != 0)
   {
      Ps3Log("[sound] SPU thread: %08x\n", result);
      return false;
   }
   return true;
}

bool StartPort()
{
   sysModuleLoad(SYSMODULE_AUDIO);
   s32 result = audioInit();
   if (result != 0)
   {
      Ps3Log("[sound] audioInit: %08x\n", result);
      return false;
   }
   audioPortParam parameters;
   memset(&parameters, 0, sizeof(parameters));
   parameters.numChannels = AUDIO_PORT_2CH;
   parameters.numBlocks = kBlocks;
   parameters.attrib = AUDIO_PORT_INITLEVEL;
   parameters.level = s_level;
   audioPortConfig config;
   if ((result = audioPortOpen(&parameters, &s_port)) != 0 ||
       (result = audioGetPortConfig(s_port, &config)) != 0)
   {
      Ps3Log("[sound] audio port: %08x\n", result);
      return false;
   }
   s_readIndex = (volatile u64 *)(u64)config.readIndex;
   s_output = (u8 *)(u64)config.audioDataStart;
   memset(s_output, 0, kBlocks * kBlockBytes);
   if ((result = audioCreateNotifyEventQueue(&s_queue, &s_queueKey)) != 0 ||
       (result = audioSetNotifyEventQueue(s_queueKey)) != 0)
   {
      Ps3Log("[sound] audio events: %08x\n", result);
      return false;
   }
   sysEventQueueDrain(s_queue);
   if ((result = audioPortStart(s_port)) != 0)
   {
      Ps3Log("[sound] audioPortStart: %08x\n", result);
      return false;
   }
   return true;
}

} // namespace

void SetLevel(float level)
{
   s_level = level;
   if (s_running)
      audioSetPortLevel(s_port, level);
}

bool Start()
{
   if (s_running)
      return true;
   for (sJob &job : s_job)
   {
      job.mix = (sMixJob *)memalign(128, sizeof(sMixJob));
      if (!job.mix)
         return false;
      memset(job.mix, 0, sizeof(sMixJob));
   }
   s_done = (volatile u32 *)memalign(128, 128);
   if (!s_memory)
      s_memory = (u8 *)memalign(MIX_BUFFER_ALIGN, kSampleMemory);
   if (!s_done || !s_memory)
      return false;
   *s_done = 0;
   s_sequence = 0;
   s_pending = false;
   s_quit = false;
   if (!StartSpu() || !StartPort())
      return false;
   s_thread = ps3::StartThread(Feed, NULL, kThreadPriority, 32 * 1024, "sound");
   s_running = s_thread != 0;
   if (s_running)
      Ps3Log("[sound] 48 kHz stereo, buffer at %p\n", (void *)s_output);
   return s_running;
}

void Shutdown()
{
   if (!s_running)
      return;
   s_running = false;
   s_quit = true;
   ps3::JoinThread(s_thread);
   audioPortStop(s_port);
   sysSpuThreadWriteSignal(s_spu, 0, MIX_QUIT);
   u32 cause, status;
   sysSpuThreadGroupJoin(s_group, &cause, &status);
   sysSpuThreadGroupDestroy(s_group);
   sysSpuImageClose(&s_image);
   audioRemoveNotifyEventQueue(s_queueKey);
   audioPortClose(s_port);
   sysEventQueueDestroy(s_queue, 0);
   audioQuit();
   s_pending = false;
   while (s_voices)
   {
      sVoice *voice = s_voices;
      s_voices = voice->next;
      voice->next = s_garbage;
      s_garbage = voice;
   }
   Collect();
}

// ---- Voices ---------------------------------------------------------------------------------

sVoice *Create(const sFormat &format, uint32_t frames, bool ring)
{
   Collect();
   if (!frames || !format.rate)
      return NULL;
   sVoice *voice = new sVoice();
   voice->frames = frames;
   voice->frameBytes = (format.bits8 ? 1 : 2) * (format.stereo ? 2 : 1);
   voice->flags = (format.stereo ? (u32)MIX_STEREO : 0) | (format.bits8 ? (u32)MIX_8BIT : 0);
   voice->ring = ring;
   voice->now = voice->wanted = kSilence;
   // The SPU reads whole lines of 128 bytes.
   voice->samples = AllocSamples((frames * voice->frameBytes + 127) & ~127u);
   if (!voice->samples)
   {
      delete voice;
      return NULL;
   }
   SetRate(voice, format.rate);
   cGuard guard;
   voice->job = s_sequence - 1;
   voice->next = s_voices;
   s_voices = voice;
   return voice;
}

void Destroy(sVoice *voice)
{
   if (!voice)
      return;
   cGuard guard;
   voice->dead = true;
   voice->playing = false;
   if (voice->audible || InUse(voice))
      return; // the feeding thread takes it out later
   for (sVoice **at = &s_voices; *at; at = &(*at)->next)
      if (*at == voice)
      {
         *at = voice->next;
         break;
      }
   voice->next = s_garbage;
   s_garbage = voice;
}

void Collect()
{
   sVoice *voice;
   {
      cGuard guard;
      voice = s_garbage;
      s_garbage = NULL;
   }
   while (voice)
   {
      sVoice *next = voice->next;
      FreeSamples(voice->samples);
      delete voice;
      voice = next;
   }
}

void *Samples(sVoice *voice)
{
   return voice->samples;
}

uint32_t RingRoom(sVoice *voice)
{
   const u32 queued = RingQueued(voice);
   return queued + kRingGap < voice->frames ? voice->frames - kRingGap - queued : 0;
}

uint32_t RingQueued(sVoice *voice)
{
   cGuard guard;
   return (u32)(voice->written - voice->played);
}

uint32_t RingSize(sVoice *voice)
{
   return voice->frames;
}

void *RingWrite(sVoice *voice, uint32_t *frames)
{
   const u32 room = RingRoom(voice);
   const u32 at = (u32)(voice->written % voice->frames);
   *frames = room < voice->frames - at ? room : voice->frames - at;
   return voice->samples + at * voice->frameBytes;
}

void RingWritten(sVoice *voice, uint32_t frames)
{
   __sync_synchronize();
   cGuard guard;
   voice->written += frames;
}

void Play(sVoice *voice, bool loop)
{
   cGuard guard;
   voice->loop = loop && !voice->ring;
   if (!voice->ring && voice->position >= voice->frames)
   {
      // From the beginning again.
      voice->position = 0;
      voice->fraction = 0;
      voice->played = 0;
   }
   voice->playing = true;
}

void Pause(sVoice *voice)
{
   cGuard guard;
   voice->playing = false;
}

bool Playing(sVoice *voice)
{
   cGuard guard;
   return voice->playing;
}

void SetPosition(sVoice *voice, uint32_t frame)
{
   cGuard guard;
   ++voice->generation;
   voice->position = voice->ring || frame > voice->frames ? 0 : frame;
   voice->fraction = 0;
   voice->played = voice->position;
   voice->written = 0;
   voice->audible = false;
}

uint32_t Position(sVoice *voice)
{
   cGuard guard;
   return voice->ring ? (u32)voice->played : voice->position;
}

void SetMix(sVoice *voice, const sMix &mix)
{
   cGuard guard;
   voice->wanted = mix;
}

void SetRate(sVoice *voice, uint32_t rate)
{
   const u32 step = (u32)(((u64)rate << 20) / kRate);
   cGuard guard;
   voice->step = step ? step : 1;
}

// ---- Everything --------------------------------------------------------------------------------

void SetPaused(bool paused)
{
   cGuard guard;
   s_paused = paused;
}

void SetReverb(const sReverb &reverb)
{
   cGuard guard;
   s_reverb.gain = reverb.gain;
   s_reverb.gain_high = reverb.gainHigh;
   s_reverb.decay = reverb.decay;
   s_reverb.decay_high = reverb.decayHigh;
   s_reverb.diffusion = reverb.diffusion;
   ++s_reverb.change;
}

sStats TakeStats()
{
   sCounters now;
   {
      cGuard guard;
      now = s_counters;
      memset(&s_counters, 0, sizeof(s_counters));
   }
   sStats stats = {};
   stats.blocks = now.blocks;
   stats.late = now.late;
   stats.skipped = now.skipped;
   stats.empty = now.empty;
   stats.voicesMax = now.voicesMax;
   if (now.blocks)
   {
      const float share = 1.0f / (float)now.blocks;
      stats.voices = (float)now.voices * share;
      stats.spuUs = Ps3TicksToMs(now.spuTicks) * 1000.0f * share;
      stats.ppuUs = Ps3TicksToMs(now.ppuTicks) * 1000.0f * share;
   }
   stats.spuMaxUs = Ps3TicksToMs(now.spuMaxTicks) * 1000.0f;
   stats.peak = now.peak;
   return stats;
}

void Record(float *samples, uint32_t frames)
{
   cGuard guard;
   s_record = samples;
   s_recordFrames = frames;
   s_recorded = 0;
}

uint32_t RecordedFrames()
{
   return s_recorded;
}

} // namespace sound
