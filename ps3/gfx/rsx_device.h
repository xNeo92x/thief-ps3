// RSX device: display buffers, memory, frame pacing, measuring.
//
// The picture is always 1920x1080. Three display buffers form a queue: every
// finished frame is shown for at least one refresh, none is skipped, and the
// PPU never runs more than two frames ahead of the screen.
#ifndef RSX_DEVICE_H
#define RSX_DEVICE_H

#include <ppu-types.h>
#include <rsx/gcm_sys.h>
#include <rsx/rsx.h>
#include <rsx/rsx_program.h>

namespace rsx
{

constexpr u32 kWidth = 1920;
constexpr u32 kHeight = 1080;

// frameMemory: bytes for FrameAlloc(), there are three times as many.
bool Init(u32 frameMemory = 4 * 1024 * 1024);
// Waits until everything is drawn and shown.
void Shutdown();

gcmContextData *Context();

// ---- Memory -------------------------------------------------------------------

// Video memory (GDDR3). The PPU writes it fast, but must not read it.
void *VideoAlloc(u32 size, u32 alignment = 128);
// The memory is reused once the RSX is done with every frame begun so far.
void VideoFree(void *memory);
u32 VideoFreeBytes();
u32 Offset(const void *memory);

// Main memory the RSX can read, valid for the current frame.
void *FrameAlloc(u32 size, u32 alignment, u32 *offset);
u32 FrameAllocUsed();

// ---- Frames ---------------------------------------------------------------------

// Waits for a free slot in the queue, then sets render target and viewport.
void BeginFrame();
// Hands the frame to the display queue.
void EndFrame();
// For measurements: the RSX begins a frame when it is complete, so that its time
// does not contain waiting for the PPU.
void HoldFrames(bool hold);
// Number of the frame being built, counted from 1.
u32 FrameNumber();
// Waits until the RSX has executed all commands so far.
void Finish();
// Sets the display buffer again, with the full viewport.
void SetScreenTarget();

struct sFrameTimes
{
   float cpuMs;   // begin to end of the frame on the PPU
   float waitMs;  // waiting for the queue before it
   float gpuMs;   // drawing on the RSX, two frames old
   u32 vblanks;   // refreshes the previous frame stayed on the screen
};
const sFrameTimes &LastTimes();

// Copies the last finished picture to main memory (1920x1080, A8R8G8B8).
bool ReadScreen(u32 *pixels);

// ---- Programs --------------------------------------------------------------------

struct sVertexProgram
{
   const rsxVertexProgram *program;
   void *ucode;
};
struct sFragmentProgram
{
   const rsxFragmentProgram *program;
   void *memory; // in video memory
   u32 offset;
};
sVertexProgram LoadVertexProgram(const void *binary);
sFragmentProgram LoadFragmentProgram(const void *binary);
void Bind(const sVertexProgram &program);
void Bind(const sFragmentProgram &program);

// ---- Drawing ---------------------------------------------------------------------

// Draws parts of the bound vertex arrays as one sequence of primitives. A range
// is (vertices - 1) << 24 | first vertex.
void DrawRanges(u32 type, const u32 *ranges, u32 count);
// Triangles by indices of 16 bits. Their array lies in video memory.
void BindIndices(u32 offset);
void DrawIndexedTriangles(u32 first, u32 count);
// Constants of the vertex program, by the number of their register.
void LoadConstants(u32 first, const f32 (*values)[4], u32 count);

} // namespace rsx

#endif // RSX_DEVICE_H
