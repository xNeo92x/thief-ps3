#include "rsx_device.h"

#include "../base/ps3_base.h"

#include <malloc.h>
#include <string.h>
#include <unordered_map>
#include <vector>

#include <sys/event_queue.h>
#include <sys/systime.h>
#include <sysutil/video.h>

// Of librsx: makes room in the command buffer.
extern "C" s32 rsxContextCallback(gcmContextData *context, u32 count);

namespace rsx
{
namespace
{

constexpr u32 kBuffers = 3;
// The PPU may begin a frame while at most this many earlier ones are not shown.
constexpr u32 kMaxAhead = 2;
constexpr u32 kCommandSize = 4 * 1024 * 1024;
constexpr u32 kFrameSlots = 3;

constexpr u8 kLabelDone = 64;    // number of the last finished frame
constexpr u8 kLabelSync = 65;    // Finish()
constexpr u8 kLabelGo = 66;      // HoldFrames()

constexpr u32 kTileAlign = 0x10000;

struct sBuffer
{
   void *memory;
   u32 offset;
};

sBuffer s_color[kBuffers];
sBuffer s_depth;
u32 s_colorPitch, s_depthPitch;
gcmSurface s_surface;

u8 *s_host;
u32 s_hostOffset;
u8 *s_frameMemory;
u32 s_frameBytes;
u32 s_frameUsed;

// Frame number n uses display buffer n % kBuffers.
u32 s_frame;
volatile u32 s_shown;     // last frame on the screen
volatile u32 s_shownAt[8];
volatile u32 s_vblank;
sys_event_queue_t s_flipQueue;
sys_event_port_t s_flipPort;

u64 s_cpuStart;
sFrameTimes s_times;
u32 s_sync;
bool s_hold, s_holding;

struct sPendingFree
{
   void *memory;
   u32 frame;
};
std::vector<sPendingFree> s_pending;
std::unordered_map<void *, u32> s_blocks; // the sizes of the blocks from VideoAlloc()
u32 s_videoUsed;
u32 s_videoSize;

vu32 *Label(u8 index)
{
   return (vu32 *)gcmGetLabelAddress(index);
}

void OnVblank(const u32)
{
   s_vblank = s_vblank + 1;
}

// The flips are in the command buffer (EndFrame), in the order of the frames.
void OnFlip(const u32)
{
   s_shown = s_shown + 1;
   s_shownAt[s_shown & 7] = s_vblank;
   sysEventPortSend(s_flipPort, 0, 0, 0);
}

bool SetVideoMode()
{
   videoState state;
   if (videoGetState(VIDEO_PRIMARY, 0, &state) == 0)
      Ps3Log("[rsx] display: resolution id %u, aspect %u, refresh %x\n",
         state.displayMode.resolution, state.displayMode.aspect, state.displayMode.refreshRates);
   if (videoGetResolutionAvailability(VIDEO_PRIMARY, VIDEO_RESOLUTION_1080, VIDEO_ASPECT_16_9, 0) != 1)
      Ps3Log("[rsx] the display does not report 1080p in 16:9, using it anyway\n");

   videoConfiguration config;
   memset(&config, 0, sizeof(config));
   config.resolution = VIDEO_RESOLUTION_1080;
   config.format = VIDEO_BUFFER_FORMAT_XRGB;
   config.aspect = VIDEO_ASPECT_16_9;
   config.pitch = s_colorPitch;
   const s32 result = videoConfigure(VIDEO_PRIMARY, &config, NULL, 0);
   if (result != 0)
   {
      Ps3Log("[rsx] videoConfigure failed: %08x\n", result);
      return false;
   }
   for (int i = 0; i < 200; ++i)
   {
      if (videoGetState(VIDEO_PRIMARY, 0, &state) != 0 || state.state != VIDEO_STATE_BUSY)
         break;
      sysUsleep(10000);
   }
   return true;
}

// A tiled buffer: the RSX spreads its pixels over the memory banks.
bool CreateBuffer(sBuffer &buffer, u32 pitch, u8 tile, u8 compression, u8 bank)
{
   const u32 lines = rsxAlign(32, kHeight);
   const u32 size = rsxAlign(kTileAlign, pitch * lines);
   buffer.memory = rsxMemalign(kTileAlign, size);
   if (!buffer.memory)
      return false;
   s_videoUsed += size;
   rsxAddressToOffset(buffer.memory, &buffer.offset);
   if (gcmSetTileInfo(tile, GCM_LOCATION_RSX, buffer.offset, size, pitch, compression, 0, bank) != 0 ||
       gcmBindTile(tile) != 0)
      Ps3Log("[rsx] tile %u refused\n", tile);
   return true;
}

void Release()
{
   if (s_holding)
      *Label(kLabelGo) = s_frame;
   s_holding = false;
}

u32 FinishedFrame()
{
   return *Label(kLabelDone);
}

void ReleasePending()
{
   const u32 finished = FinishedFrame();
   size_t kept = 0;
   for (size_t i = 0; i < s_pending.size(); ++i)
   {
      if ((s32)(finished - s_pending[i].frame) >= 0)
      {
         const auto block = s_blocks.find(s_pending[i].memory);
         if (block != s_blocks.end())
         {
            s_videoUsed -= block->second;
            s_blocks.erase(block);
         }
         rsxFree(s_pending[i].memory);
      }
      else
         s_pending[kept++] = s_pending[i];
   }
   s_pending.resize(kept);
}

} // namespace

bool Init(u32 frameMemory)
{
   s_frameBytes = frameMemory;
   const u32 hostBytes = rsxAlign(1024 * 1024, kCommandSize + kFrameSlots * s_frameBytes);
   s_host = (u8 *)memalign(1024 * 1024, hostBytes);
   if (!s_host)
      return false;
   gcmInitDefaultFifoMode(GCM_DEFAULT_FIFO_MODE_CONDITIONAL);
   rsxInit(NULL, kCommandSize, hostBytes, s_host);

   gcmConfiguration config;
   gcmGetConfiguration(&config);
   s_videoSize = config.localSize;
   Ps3Log("[rsx] video memory %u MB, core %u MHz, memory %u MHz\n",
      config.localSize >> 20, config.coreFreq / 1000000, config.memoryFreq / 1000000);

   s_colorPitch = gcmGetTiledPitchSize(kWidth * 4);
   s_depthPitch = gcmGetTiledPitchSize(kWidth * 4);
   if (!SetVideoMode())
      return false;
   gcmSetFlipMode(GCM_FLIP_VSYNC);

   for (u32 i = 0; i < kBuffers; ++i)
   {
      if (!CreateBuffer(s_color[i], s_colorPitch, (u8)i, GCM_COMPMODE_DISABLED, (u8)i))
         return false;
      gcmSetDisplayBuffer((u8)i, s_color[i].offset, s_colorPitch, kWidth, kHeight);
   }
   if (!CreateBuffer(s_depth, s_depthPitch, kBuffers, GCM_COMPMODE_Z32_SEPSTENCIL, 3))
      return false;
   if (gcmBindZcull(0, s_depth.offset, rsxAlign(64, kWidth), rsxAlign(64, kHeight), 0,
          GCM_ZCULL_Z24S8, GCM_SURFACE_CENTER_1, GCM_ZCULL_LESS, GCM_ZCULL_LONES,
          GCM_SCULL_SFUNC_LESS, 0x80, 0xff) != 0)
      Ps3Log("[rsx] zcull region refused\n");

   rsxAddressToOffset(s_host, &s_hostOffset);
   s_frameMemory = s_host + kCommandSize;

   memset(&s_surface, 0, sizeof(s_surface));
   s_surface.type = GCM_SURFACE_TYPE_LINEAR;
   s_surface.antiAlias = GCM_SURFACE_CENTER_1;
   s_surface.colorFormat = GCM_SURFACE_A8R8G8B8;
   s_surface.colorTarget = GCM_SURFACE_TARGET_0;
   for (u32 i = 0; i < GCM_MAX_MRT_COUNT; ++i)
   {
      s_surface.colorLocation[i] = GCM_LOCATION_RSX;
      s_surface.colorPitch[i] = i ? 64 : s_colorPitch;
   }
   s_surface.depthFormat = GCM_SURFACE_ZETA_Z24S8;
   s_surface.depthLocation = GCM_LOCATION_RSX;
   s_surface.depthOffset = s_depth.offset;
   s_surface.depthPitch = s_depthPitch;
   s_surface.width = kWidth;
   s_surface.height = kHeight;

   *Label(kLabelDone) = 0;
   *Label(kLabelSync) = 0;

   sys_event_queue_attr_t attributes = {SYS_EVENT_QUEUE_PRIO, SYS_EVENT_QUEUE_PPU, "flip"};
   sysEventQueueCreate(&s_flipQueue, &attributes, SYS_EVENT_QUEUE_KEY_LOCAL, 32);
   sysEventPortCreate(&s_flipPort, SYS_EVENT_PORT_LOCAL, SYS_EVENT_PORT_NO_NAME);
   sysEventPortConnectLocal(s_flipPort, s_flipQueue);
   gcmSetFlipHandler(OnFlip);
   gcmSetVBlankHandler(OnVblank);
   Finish();
   return true;
}

void Shutdown()
{
   Finish();
   for (int i = 0; i < 100 && s_shown != s_frame; ++i)
      sysUsleep(1000);
   gcmSetVBlankHandler(NULL);
   gcmSetFlipHandler(NULL);
   sysEventPortDisconnect(s_flipPort);
   sysEventPortDestroy(s_flipPort);
   sysEventQueueDestroy(s_flipQueue, SYS_EVENT_QUEUE_FORCE_DESTROY);
}

gcmContextData *Context()
{
   return gGcmContext;
}

void *VideoAlloc(u32 size, u32 alignment)
{
   size = rsxAlign(128, size);
   void *memory = rsxMemalign(alignment < 128 ? 128 : alignment, size);
   if (!memory && !s_pending.empty())
   {
      Finish();
      ReleasePending();
      memory = rsxMemalign(alignment < 128 ? 128 : alignment, size);
   }
   if (memory)
   {
      s_blocks[memory] = size;
      s_videoUsed += size;
   }
   return memory;
}

void VideoFree(void *memory)
{
   if (memory)
      s_pending.push_back({memory, s_frame});
}

u32 VideoFreeBytes()
{
   return s_videoSize - s_videoUsed;
}

u32 Offset(const void *memory)
{
   u32 offset = 0;
   rsxAddressToOffset(memory, &offset);
   return offset;
}

void *FrameAlloc(u32 size, u32 alignment, u32 *offset)
{
   const u32 start = rsxAlign(alignment, s_frameUsed);
   if (start + size > s_frameBytes)
      return NULL;
   s_frameUsed = start + size;
   u8 *memory = s_frameMemory + (s_frame % kFrameSlots) * s_frameBytes + start;
   if (offset)
      *offset = s_hostOffset + (u32)(memory - s_host);
   return memory;
}

u32 FrameAllocUsed()
{
   return s_frameUsed;
}

void SetScreenTarget()
{
   gcmContextData *context = gGcmContext;
   s_surface.colorOffset[0] = s_color[s_frame % kBuffers].offset;
   for (u32 i = 1; i < GCM_MAX_MRT_COUNT; ++i)
      s_surface.colorOffset[i] = s_surface.colorOffset[0];
   rsxSetSurface(context, &s_surface);

   const f32 scale[4] = {kWidth * 0.5f, kHeight * -0.5f, 0.5f, 0.0f};
   const f32 offset[4] = {kWidth * 0.5f, kHeight * 0.5f, 0.5f, 0.0f};
   rsxSetViewport(context, 0, 0, kWidth, kHeight, 0.0f, 1.0f, scale, offset);
   rsxSetScissor(context, 0, 0, kWidth, kHeight);
}

void BeginFrame()
{
   const u64 start = Ps3Ticks();
   ++s_frame;
   while (s_frame - s_shown > kMaxAhead)
   {
      sys_event_t event;
      sysEventQueueReceive(s_flipQueue, &event, 20000);
   }
   sysEventQueueDrain(s_flipQueue);
   ReleasePending();
   s_frameUsed = 0;

   s_cpuStart = Ps3Ticks();
   s_times.waitMs = Ps3TicksToMs(s_cpuStart - start);
   if (s_frame > 3)
   {
      const u32 slot = (s_frame - 3) & 7;
      s_times.gpuMs = (float)(gcmGetTimeStamp(slot * 2 + 1) - gcmGetTimeStamp(slot * 2)) * 1e-6f;
      s_times.vblanks = s_shownAt[s_shown & 7] - s_shownAt[(s_shown - 1) & 7];
   }

   gcmContextData *context = gGcmContext;
   s_holding = s_hold;
   if (s_holding)
      rsxSetWaitLabel(context, kLabelGo, s_frame);
   rsxSetTimeStamp(context, (s_frame & 7) * 2);
   SetScreenTarget();
}

void EndFrame()
{
   gcmContextData *context = gGcmContext;
   rsxSetTimeStamp(context, (s_frame & 7) * 2 + 1);
   rsxSetWriteBackendLabel(context, kLabelDone, s_frame);
   // Once the previous flip has happened, the buffer of the next frame is free
   // and every frame stays on the screen for at least one refresh. The RSX waits
   // here only when it is two frames ahead of the screen.
   if (s_frame > 1)
      gcmSetWaitFlip(context);
   gcmSetFlip(context, (u8)(s_frame % kBuffers));
   rsxFlushBuffer(context);
   Release();
   s_times.cpuMs = Ps3TicksToMs(Ps3Ticks() - s_cpuStart);
}

void HoldFrames(bool hold)
{
   s_hold = hold;
}

u32 FrameNumber()
{
   return s_frame;
}

void Finish()
{
   gcmContextData *context = gGcmContext;
   ++s_sync;
   rsxSetWriteBackendLabel(context, kLabelSync, s_sync);
   rsxFlushBuffer(context);
   Release();
   while (*Label(kLabelSync) != s_sync)
      sysUsleep(50);
}

const sFrameTimes &LastTimes()
{
   return s_times;
}

bool ReadScreen(u32 *pixels)
{
   if (!s_frame)
      return false;
   // The RSX copies the picture: reading video memory with the PPU is slow.
   const u32 lineBytes = kWidth * 4;
   const u32 blockLines = s_frameBytes / lineBytes;
   void *staging = s_frameMemory + ((s_frame + 1) % kFrameSlots) * s_frameBytes;
   const u32 stagingOffset = s_hostOffset + (u32)((u8 *)staging - s_host);
   gcmContextData *context = gGcmContext;
   Finish();
   const u32 source = s_color[s_frame % kBuffers].offset;
   for (u32 line = 0; line < kHeight; line += blockLines)
   {
      const u32 lines = kHeight - line < blockLines ? kHeight - line : blockLines;
      rsxSetTransferData(context, GCM_TRANSFER_LOCAL_TO_MAIN, stagingOffset, lineBytes,
         source + line * s_colorPitch, s_colorPitch, lineBytes, lines);
      Finish();
      memcpy(pixels + line * kWidth, staging, lines * lineBytes);
   }
   return true;
}

sVertexProgram LoadVertexProgram(const void *binary)
{
   sVertexProgram result;
   result.program = (const rsxVertexProgram *)binary;
   u32 size;
   rsxVertexProgramGetUCode(result.program, &result.ucode, &size);
   return result;
}

sFragmentProgram LoadFragmentProgram(const void *binary)
{
   sFragmentProgram result;
   result.program = (const rsxFragmentProgram *)binary;
   void *ucode;
   u32 size;
   rsxFragmentProgramGetUCode(result.program, &ucode, &size);
   result.memory = VideoAlloc(size, 64);
   memcpy(result.memory, ucode, size);
   result.offset = Offset(result.memory);
   return result;
}

void Bind(const sVertexProgram &program)
{
   rsxLoadVertexProgram(gGcmContext, program.program, program.ucode);
}

void Bind(const sFragmentProgram &program)
{
   rsxLoadFragmentProgramLocation(gGcmContext, program.program, program.offset, GCM_LOCATION_RSX);
}

void DrawRanges(u32 type, const u32 *ranges, u32 count)
{
   constexpr u32 kBeginEnd = 1 << 18 | 0x1808;
   constexpr u32 kDrawArrays = 0x40000000 | 0x1814;
   constexpr u32 kInvalidate = 0x40000000 | 3 << 18 | 0x1714; // as rsxDrawVertexArray() does it
   gcmContextData *context = gGcmContext;
   while (count)
   {
      const u32 part = count < 1536 ? count : 1536;
      const u32 words = part + 9;
      if (context->current + words > context->end && rsxContextCallback(context, words) != 0)
         return;
      u32 *command = context->current;
      *command++ = kInvalidate;
      *command++ = 0;
      *command++ = 0;
      *command++ = 0;
      *command++ = kBeginEnd;
      *command++ = type;
      *command++ = kDrawArrays | part << 18;
      for (u32 i = 0; i < part; ++i)
         *command++ = ranges[i];
      *command++ = kBeginEnd;
      *command++ = 0;
      context->current = command;
      ranges += part;
      count -= part;
   }
}

void BindIndices(u32 offset)
{
   constexpr u32 kIndexArray = 2 << 18 | 0x181c;
   gcmContextData *context = gGcmContext;
   if (context->current + 3 > context->end && rsxContextCallback(context, 3) != 0)
      return;
   u32 *command = context->current;
   *command++ = kIndexArray;
   *command++ = offset;
   *command++ = GCM_INDEX_TYPE_16B << 4 | GCM_LOCATION_RSX;
   context->current = command;
}

void DrawIndexedTriangles(u32 first, u32 count)
{
   constexpr u32 kBeginEnd = 1 << 18 | 0x1808;
   constexpr u32 kDrawIndices = 0x40000000 | 0x1824;
   constexpr u32 kInvalidate = 1 << 18 | 0x1714;
   gcmContextData *context = gGcmContext;
   while (count)
   {
      const u32 part = count < 1536 * 256 ? count : 1536 * 256;
      const u32 ranges = (part + 255) / 256;
      const u32 words = ranges + 7;
      if (context->current + words > context->end && rsxContextCallback(context, words) != 0)
         return;
      u32 *command = context->current;
      *command++ = kInvalidate;
      *command++ = 0;
      *command++ = kBeginEnd;
      *command++ = GCM_TYPE_TRIANGLES;
      *command++ = kDrawIndices | ranges << 18;
      for (u32 rest = part; rest;)
      {
         const u32 length = rest < 256 ? rest : 256;
         *command++ = (length - 1) << 24 | first;
         first += length;
         rest -= length;
      }
      *command++ = kBeginEnd;
      *command++ = 0;
      context->current = command;
      count -= part;
   }
}

void LoadConstants(u32 first, const f32 (*values)[4], u32 count)
{
   gcmContextData *context = gGcmContext;
   while (count)
   {
      const u32 part = count < 8 ? count : 8;
      const u32 words = 2 + part * 4;
      if (context->current + words > context->end && rsxContextCallback(context, words) != 0)
         return;
      u32 *command = context->current;
      *command++ = (1 + part * 4) << 18 | 0x1efc;
      *command++ = first;
      const f32 *source = values[0];
      f32 *target = (f32 *)command;
      for (u32 i = 0; i < part * 4; ++i)
         target[i] = source[i];
      context->current = command + part * 4;
      values += part;
      first += part;
      count -= part;
   }
}

} // namespace rsx
