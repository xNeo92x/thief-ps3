// Plays test signals through the sound mixer and records the output. Every test
// writes USRDIR/sound_<name>.raw: 48 kHz stereo, 32-bit floats, big-endian.
// tools/ps3/soundcheck.py compares them with what they should be.
#include "sound_test.h"

#include "../base/ps3_base.h"
#include "../sound/sound_out.h"

#include <malloc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/systime.h>

namespace
{

constexpr uint32_t kRecord = 48000;
float *s_samples;

// Waits for the recording and saves it.
void Save(const char *name)
{
   for (int i = 0; i < 300 && sound::RecordedFrames() < kRecord; ++i)
      sysUsleep(10000);
   const uint32_t frames = sound::RecordedFrames();
   sound::Record(NULL, 0);
   char path[128];
   snprintf(path, sizeof(path), PS3_USR_DIR "/sound_%s.raw", name);
   FILE *file = fopen(path, "wb");
   if (file)
   {
      fwrite(s_samples, 8, frames, file);
      fclose(file);
   }
   const sound::sStats stats = sound::TakeStats();
   Ps3Log("[sound] %-10s %5u frames, %u blocks, late %u, skipped %u, empty %u, voices %.1f, SPU %.0f us (most %.0f), PPU %.1f us, peak %.3f\n",
      name, frames, stats.blocks, stats.late, stats.skipped, stats.empty, stats.voices, stats.spuUs,
      stats.spuMaxUs, stats.ppuUs, stats.peak);
}

short Sine(double frequency, double rate, uint32_t frame, double amplitude)
{
   return (short)lrint(sin(2.0 * M_PI * frequency / rate * frame) * amplitude * 32767.0);
}

// Waits until nothing is left of the last test.
void Finish(sound::sVoice *voice)
{
   sound::Destroy(voice);
   sysUsleep(100000);
   sound::TakeStats();
}

sound::sMix Mix(float left, float right, float wet = 0.0f, float lowpass = 1.0f)
{
   sound::sMix mix = {left, right, wet, lowpass};
   return mix;
}

// 1 kHz, left only, 22.05 kHz mono 16 bit, looped: resampling and the loop's seam.
void Loop()
{
   sound::sVoice *voice = sound::Create({22050, false, false}, 2205, false);
   short *samples = (short *)sound::Samples(voice);
   for (uint32_t i = 0; i < 2205; ++i)
      samples[i] = Sine(1000.0, 22050.0, i, 0.5);
   sound::SetMix(voice, Mix(1.0f, 0.0f));
   sound::Play(voice, true);
   sound::Record(s_samples, kRecord);
   Save("loop");
   Finish(voice);
}

// Left 500 Hz, right 1500 Hz, 11.025 kHz stereo 8 bit, once: ends after 0.5 s.
void Once()
{
   const uint32_t frames = 5512;
   sound::sVoice *voice = sound::Create({11025, true, true}, frames, false);
   uint8_t *samples = (uint8_t *)sound::Samples(voice);
   for (uint32_t i = 0; i < frames; ++i)
   {
      samples[i * 2] = (uint8_t)(128 + Sine(500.0, 11025.0, i, 0.5) / 256);
      samples[i * 2 + 1] = (uint8_t)(128 + Sine(1500.0, 11025.0, i, 0.25) / 256);
   }
   sound::SetMix(voice, Mix(1.0f, 1.0f));
   sound::Record(s_samples, kRecord);
   sound::Play(voice, false);
   Save("once");
   Ps3Log("[sound] once: %s, position %u of %u\n", sound::Playing(voice) ? "still playing" : "ended",
      sound::Position(voice), frames);
   Finish(voice);
}

// 700 Hz, right only, 44.1 kHz from a ring that is refilled in uneven pieces.
void Ring()
{
   sound::sVoice *voice = sound::Create({44100, false, false}, 10007, true);
   sound::SetMix(voice, Mix(0.0f, 0.8f));
   uint32_t written = 0;
   bool started = false;
   for (int i = 0; i < 400 && (!started || sound::RecordedFrames() < kRecord); ++i)
   {
      uint32_t left = started ? 500 + (uint32_t)(i * 7919 % 2500) : 8000;
      while (left)
      {
         uint32_t part;
         short *to = (short *)sound::RingWrite(voice, &part);
         if (part > left)
            part = left;
         if (!part)
            break;
         for (uint32_t n = 0; n < part; ++n)
            to[n] = Sine(700.0, 44100.0, written + n, 0.9);
         sound::RingWritten(voice, part);
         written += part;
         left -= part;
      }
      if (!started)
      {
         sound::Record(s_samples, kRecord);
         sound::Play(voice, false);
         started = true;
      }
      sysUsleep(16000);
   }
   Save("ring");
   Finish(voice);
}

// 300 Hz with volume changes, pauses and a new position.
void Changes()
{
   sound::sVoice *voice = sound::Create({22050, false, false}, 22050, false);
   short *samples = (short *)sound::Samples(voice);
   for (uint32_t i = 0; i < 22050; ++i)
      samples[i] = Sine(300.0, 22050.0, i, 0.8);
   sound::SetMix(voice, Mix(0.5f, 0.5f));
   sound::Record(s_samples, kRecord);
   sound::Play(voice, true);
   sysUsleep(200000);
   sound::SetMix(voice, Mix(0.1f, 0.9f));
   sysUsleep(200000);
   sound::Pause(voice);
   const uint32_t before = sound::Position(voice);
   sysUsleep(200000);
   const uint32_t after = sound::Position(voice);
   sound::Play(voice, true);
   sysUsleep(100000);
   sound::SetRate(voice, 11025);
   sysUsleep(100000);
   sound::Pause(voice);
   sysUsleep(20000);
   sound::SetPosition(voice, 5000);
   sound::Play(voice, true);
   Save("changes");
   Ps3Log("[sound] changes: position %u at the pause, %u after it\n", before, after);
   Finish(voice);
}

// A click into the reverb: its decay.
void Reverb()
{
   sound::sReverb reverb = {0.5f, 0.8f, 1.5f, 0.6f, 1.0f};
   sound::SetReverb(reverb);
   sound::sVoice *voice = sound::Create({48000, false, false}, 4800, false);
   short *samples = (short *)sound::Samples(voice);
   memset(samples, 0, 4800 * sizeof(short));
   for (int i = 0; i < 48; ++i)
      samples[i] = (short)((i * 7919 % 2 ? 1 : -1) * 16000 + (i * 104729 % 8000));
   sound::SetMix(voice, Mix(0.0f, 0.0f, 1.0f));
   sound::Record(s_samples, kRecord);
   sound::Play(voice, false);
   Save("reverb");
   reverb.gain = 0.0f;
   sound::SetReverb(reverb);
   Finish(voice);
}

// White noise through the low-pass filter.
void Lowpass()
{
   sound::sVoice *voice = sound::Create({48000, false, false}, 48000, false);
   short *samples = (short *)sound::Samples(voice);
   uint32_t seed = 1;
   for (uint32_t i = 0; i < 48000; ++i)
   {
      seed = seed * 1664525u + 1013904223u;
      samples[i] = (short)((int)(seed >> 16) - 32768) / 4;
   }
   sound::SetMix(voice, Mix(1.0f, 0.0f, 0.0f, 0.2f));
   sound::Record(s_samples, kRecord);
   sound::Play(voice, true);
   Save("lowpass");
   Finish(voice);
}

// As many voices as there can be, starting and ending all the time.
void Many()
{
   sound::sVoice *voices[60] = {};
   sound::Record(s_samples, kRecord);
   uint32_t seed = 7;
   for (int round = 0; round < 120; ++round)
   {
      for (int i = 0; i < 60; ++i)
      {
         seed = seed * 1664525u + 1013904223u;
         if (voices[i] && ((seed >> 20) & 7) == 0)
         {
            sound::Destroy(voices[i]);
            voices[i] = NULL;
         }
         if (!voices[i])
         {
            const uint32_t rate = 8000 + (seed >> 17);
            const uint32_t frames = 1 + ((seed >> 8) & 8191);
            voices[i] = sound::Create({rate, (seed & 1024) != 0, (seed & 2048) != 0}, frames, false);
            uint8_t *bytes = (uint8_t *)sound::Samples(voices[i]);
            const uint32_t size = frames * ((seed & 1024) ? 2 : 1) * ((seed & 2048) ? 1 : 2);
            memset(bytes, (seed & 2048) ? 0x80 : 0, size);
            const float volume = 0.02f;
            sound::SetMix(voices[i], Mix(volume, volume));
            sound::Play(voices[i], (seed & 4096) != 0);
         }
      }
      sysUsleep(8000);
   }
   Save("many");
   for (sound::sVoice *voice : voices)
      Finish(voice);
}

} // namespace

void TestSound(bool loud)
{
   sound::SetLevel(loud ? 1.0f : 0.0f);
   if (!sound::Start())
      return;
   s_samples = (float *)malloc(kRecord * 8);
   if (!s_samples)
      return;
   sysUsleep(50000);
   sound::TakeStats();
   Loop();
   Once();
   Ring();
   Changes();
   Reverb();
   Lowpass();
   Many();
   sound::Shutdown();
   free(s_samples);
   Ps3Log("[sound] test done\n");
}
