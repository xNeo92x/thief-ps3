// Watches the engine's thread. When it hangs, the log tells where, and after a while
// the program ends: otherwise only switching off the console would help. An error in it
// (an access to memory that does not exist) silently ends this thread and nothing else:
// the log tells where, too. For that the engine runs on a stack that belongs to us: the
// system takes its own one back at once.
//
// The system does not let us stop another thread or read its registers, but its stack
// can be read. Every frame on it points to the one before, so the chain has to be
// followed from the outer end: a function's frame holds the address to which the
// function it has called returns, and that one's code tells how large its frame is.
#include "ps3_base.h"
#include "ps3_profile.h"

#include <ppu-types.h>
#include <lv2/process.h>
#include <sys/process.h>
#include <sys/systime.h>
#include <sys/thread.h>

#include <stdio.h>

extern "C" char __executable_start[] __attribute__((weak));
extern "C" char etext[] __attribute__((weak));

namespace
{

// Loading a level takes up to 10 seconds.
constexpr int kReportSeconds = 15;
constexpr int kExitSeconds = 60;

constexpr u64 kUntouched = 0x5441434b454e4421ull; // at the end of the stack

volatile u32 s_alive;
volatile bool s_running;
u64 s_outer, s_lowest; // the frame of the outermost function, the end of the stack
sys_ppu_thread_t s_thread;

u32 Code(u64 address)
{
   return *(const volatile u32 *)address;
}

u64 Stack(u64 address)
{
   return *(const volatile u64 *)address;
}

bool IsCode(u64 address)
{
   return address >= (u64)__executable_start && address < (u64)etext && !(address & 3);
}

// The distance of a jump, for the codes of b and bl.
s64 Distance(u32 code)
{
   return (s32)(code << 6) >> 6 & ~3;
}

// Follows the code from "address" on until a frame is made.
u32 FrameSize(u64 address, int instructions)
{
   s32 r0 = 0;
   for (int i = 0; i < instructions && IsCode(address); ++i, address += 4)
   {
      const u32 code = Code(address);
      if (i < 5 && (code & 0xfc000003) == 0x48000000) // b: the linker's bridge to a function far away
         address += Distance(code) - 4;
      if ((code & 0xffff0003) == 0xf8210001) // stdu r1,-n(r1)
         return (u32) - (s16)(code & 0xfffc);
      if (code == 0x7c21016a)                // stdux r1,r1,r0
         return (u32)-r0;
      if ((code & 0xffff0000) == 0x3c000000) // lis r0,n
         r0 = (s32)(code << 16);
      if ((code & 0xffff0000) == 0x60000000) // ori r0,r0,n
         r0 |= code & 0xffff;
      if (code == 0x4e800020)                // blr
         break;
   }
   return 0;
}

// Does the function around this place make a frame of this size?
bool HasFrame(u64 address, u32 size)
{
   for (int i = 0; i < 32768 && IsCode(address); ++i, address -= 4)
   {
      const u32 code = Code(address);
      if ((code & 0xffff0003) == 0xf8210001)
         return FrameSize(address, 1) == size;
      if (code == 0x7c21016a)
         return FrameSize(address - 64, 17) == size;
   }
   return false;
}

// The frame of the function that was called from the one with this frame, 0 if there is none.
u64 NextFrame(u64 frame, u64 returnAddress)
{
   const u32 call = Code(returnAddress - 4);
   if ((call & 0xfc000003) == 0x48000001) // bl
   {
      const u32 size = FrameSize(returnAddress - 4 + Distance(call), 200);
      return size && frame - size >= s_lowest && Stack(frame - size) == frame ? frame - size : 0;
   }
   // A call through a pointer: old frames may lie there as well.
   for (u64 next = frame - 112; next >= s_lowest && frame - next < 1024 * 1024; next -= 16)
      if (Stack(next) == frame && IsCode(Stack(next + 16)) && HasFrame(Stack(next + 16), (u32)(frame - next)))
         return next;
   return 0;
}

// The last ones may have returned already: what they left on the stack looks the same.
void PrintCalls()
{
   char line[160];
   int length = 0;
   u64 frame = s_outer;
   for (int i = 0; i < 64 && frame; ++i)
   {
      const u64 returnAddress = Stack(frame + 16);
      if (!IsCode(returnAddress))
         break;
      length += snprintf(line + length, sizeof(line) - length, " %08x", (u32)returnAddress);
      if (i % 10 == 9)
      {
         Ps3Log("[watch] calls:%s\n", line);
         length = 0;
      }
      frame = NextFrame(frame, returnAddress);
   }
   if (length)
      Ps3Log("[watch] calls:%s\n", line);
   Ps3LogFlush();
}

void Report(int seconds)
{
   Ps3Log("\n[watch] no sign of life for %d s\n", seconds);
#ifdef PS3_PROFILE
   Ps3ZonePrintOpen();
#endif
   PrintCalls();
}


void Watch(void *)
{
   u32 alive = s_alive;
   int seconds = 0;
   bool full = false;
   while (s_running)
   {
      sysSleep(1);
      if (!full && Stack(s_lowest) != kUntouched)
      {
         full = true;
         Ps3Log("[watch] the engine's stack is too small\n");
      }
      if (alive != s_alive)
      {
         if (seconds >= kReportSeconds)
            Ps3Log("[watch] it goes on after %d s\n", seconds);
         alive = s_alive;
         seconds = 0;
         continue;
      }
      ++seconds;
      if (seconds == kReportSeconds || seconds == kReportSeconds + 5)
         Report(seconds);
      if (seconds == kExitSeconds)
      {
         Ps3Log("[watch] the program ends\n");
         Ps3LogFlush();
         sysSleep(1);
         sysProcessExit(1);
      }
   }
   sysThreadExit(0);
}

} // namespace

extern "C" void Ps3WatchStart(void *stack)
{
   u64 frame;
   __asm__ volatile("mr %0,1" : "=r"(frame));
   s_outer = Stack(frame);
   s_lowest = (u64)stack;
   *(u64 *)stack = kUntouched;
   s_running = true;
   // Before the engine's thread in the queue, or it would not run.
   if (sysThreadCreate(&s_thread, Watch, NULL, 500, 16 * 1024, THREAD_JOINABLE, (char *)"watch") != 0)
      s_running = false;
}

extern "C" void Ps3WatchAlive(void)
{
   ++s_alive;
}

extern "C" void Ps3WatchStop(void)
{
   if (!s_running)
      return;
   s_running = false;
   u64 result;
   sysThreadJoin(s_thread, &result);
}

extern "C" void Ps3WatchEnded(void)
{
   s_running = false;
   Ps3Log("\n[watch] the engine's thread has ended by an error\n");
#ifdef PS3_PROFILE
   Ps3ZonePrintOpen();
#endif
   PrintCalls();
}

extern "C" void Ps3CallOnStack(void (*function)(void), void *stack, size_t size)
{
   // The first frame there points to this function's one, so that the chain goes on.
   const u64 frame = (((u64)stack + size) & ~15ull) - 128;
   u64 own;
   __asm__ volatile("mr %0,1" : "=r"(own));
   *(u64 *)frame = own;
   // A pointer to a function points to its address and its table of contents.
   __asm__ volatile("mr 30,1\n\t"
                    "mr 1,%0\n\t"
                    "std 2,40(1)\n\t"
                    "ld 0,0(%1)\n\t"
                    "ld 2,8(%1)\n\t"
                    "mtctr 0\n\t"
                    "bctrl\n\t"
                    "ld 2,40(1)\n\t"
                    "mr 1,30"
                    :
                    : "b"(frame), "b"(function)
                    : "r0", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "r30", "lr",
                      "ctr", "xer", "cr0", "cr1", "cr2", "cr3", "cr4", "cr5", "cr6", "cr7", "memory", "fr0",
                      "fr1", "fr2", "fr3", "fr4", "fr5", "fr6", "fr7", "fr8", "fr9", "fr10", "fr11", "fr12",
                      "fr13", "v0", "v1", "v2", "v3", "v4", "v5", "v6", "v7", "v8", "v9", "v10", "v11",
                      "v12", "v13", "v14", "v15", "v16", "v17", "v18", "v19");
}
