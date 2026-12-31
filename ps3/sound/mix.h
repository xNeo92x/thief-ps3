// What the PPU tells the mixer on the SPU, once per block of 256 frames.
// Shared by sound_out.cpp (PPU) and spu_mixer.c (SPU).
#ifndef PS3_MIX_H
#define PS3_MIX_H

#define MIX_FRAMES 256      // frames per block of the audio port, 48 kHz
#define MIX_VOICES 64
#define MIX_TAPS   8        // length of the interpolation filter
#define MIX_HISTORY 3       // frames before the position the filter reads
#define MIX_BUFFER_ALIGN 128

enum
{
   MIX_STEREO = 1,          // two channels, interleaved
   MIX_8BIT   = 2,          // unsigned 8 bit, otherwise signed 16 bit
   MIX_WRAP   = 4,          // the buffer is a loop or a ring
   MIX_BEFORE = 8,          // the frames before the position have been played
};

// One playing sound. 96 bytes; the SPU returns position, fraction and state.
typedef struct sMixVoice
{
   unsigned data;           // address of the samples, aligned to MIX_BUFFER_ALIGN
   unsigned frames;         // length of the buffer
   unsigned position;       // frame the block starts at
   unsigned fraction;       // and 1/2^32 frames
   unsigned step;           // frames per frame of the output, 12.20 fixed point
   unsigned filled;         // frames that may be read from the position on
   unsigned flags;
   unsigned id;             // for the PPU
   // Gains at the start and at the end of the block; they run in between.
   float left[2];
   float right[2];
   float wet[2];            // into the reverb
   float lowpass[2];        // 1 = open, towards 0 = more muffled
   float state[2];          // of the low-pass filter, left and right
   unsigned played;         // result: frames of the source used up
   unsigned pad[5];
} sMixVoice;

typedef struct sMixReverb
{
   float gain;              // 0 = off
   float gain_high;         // share of the high frequencies
   float decay;             // seconds to -60 dB
   float decay_high;        // the same for high frequencies, as a factor
   float diffusion;
   float density;
   unsigned change;         // counts up with every change
   unsigned pad;
} sMixReverb;

typedef struct sMixJob
{
   unsigned voices;
   unsigned output;         // address of the block: 256 x left, right (float)
   unsigned sequence;       // written to "done" when the block is complete
   unsigned done;           // address of that word
   float master[2];         // gain at the start and at the end
   float peak;              // result: loudest sample before the limiter
   unsigned time;           // result: SPU time, in ticks of the decrementer
   sMixReverb reverb;
   unsigned pad[16];
   sMixVoice voice[MIX_VOICES];
} __attribute__((aligned(128))) sMixJob;

#define MIX_QUIT 0xffffffffu // signal: leave

#endif // PS3_MIX_H
