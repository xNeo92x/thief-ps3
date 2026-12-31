// Sound output of the PS3.
//
// A voice plays from a buffer of its own in main memory. One SPU mixes all
// voices (spu_mixer.c) straight into the buffer of the audio port, 48 kHz stereo;
// a thread hands it the next block of 256 frames every 5.3 ms.
#ifndef PS3_SOUND_OUT_H
#define PS3_SOUND_OUT_H

#include <stdint.h>

namespace sound
{

struct sVoice;

struct sFormat
{
   uint32_t rate; // frames per second
   bool stereo;
   bool bits8;    // unsigned 8 bit, otherwise 16 bit in the PS3's byte order
};

// How a voice sounds. Changes are spread over one block.
struct sMix
{
   float left, right;
   float wet;     // into the reverb
   float lowpass; // 1 = open; coefficient of a one-pole filter
};

struct sReverb
{
   float gain;       // 0 = off
   float gainHigh;   // share of the high frequencies
   float decay;      // seconds until the reverb is 60 dB down
   float decayHigh;  // the same for high frequencies, as a factor
   float diffusion;
};

bool Start();
void Shutdown();

// ---- Voices ----------------------------------------------------------------------
// The buffer of a ring is filled while it plays, all others once before.

sVoice *Create(const sFormat &format, uint32_t frames, bool ring);
// Fades the voice out within one block. Do not use it afterwards.
void Destroy(sVoice *voice);
// Frees the memory of destroyed voices. Create() does it, too.
void Collect();

// The samples of a voice that is not a ring.
void *Samples(sVoice *voice);
// Frames a ring has room for.
uint32_t RingRoom(sVoice *voice);
// Frames of a ring that have not been played yet.
uint32_t RingQueued(sVoice *voice);
uint32_t RingSize(sVoice *voice);
// Where to write the next frames, and how many fit there in one piece.
void *RingWrite(sVoice *voice, uint32_t *frames);
void RingWritten(sVoice *voice, uint32_t frames);

void Play(sVoice *voice, bool loop);
// Keeps the position.
void Pause(sVoice *voice);
// False once a voice has been paused or has come to its end. A ring has no end.
bool Playing(sVoice *voice);
// A ring is empty afterwards and counts from 0 again.
void SetPosition(sVoice *voice, uint32_t frame);
// Frame in the buffer; for a ring the frames played.
uint32_t Position(sVoice *voice);

void SetMix(sVoice *voice, const sMix &mix);
void SetRate(sVoice *voice, uint32_t rate);

// ---- Everything ---------------------------------------------------------------------

void SetPaused(bool paused);
// Volume of the console's output, 0 = silent (tests). Not in recordings. It may be
// set before Start().
void SetLevel(float level);
void SetReverb(const sReverb &reverb);

struct sStats
{
   uint32_t blocks;
   uint32_t late;        // blocks the SPU had not finished in time
   uint32_t skipped;     // blocks that were not mixed
   uint32_t empty;       // blocks in which a ring had run dry
   uint32_t voicesMax;
   float voices;         // average
   float spuUs, spuMaxUs;// SPU time per block
   float ppuUs;          // time of the feeding thread per block
   float peak;           // loudest sample, 1 = full scale
};
// The numbers since the last call.
sStats TakeStats();

// Copies the output (left, right) to memory until it is full.
void Record(float *samples, uint32_t frames);
uint32_t RecordedFrames();

} // namespace sound

#endif // PS3_SOUND_OUT_H
