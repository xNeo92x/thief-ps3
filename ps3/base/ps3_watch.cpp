// Watches the engine's thread. When it hangs, the log tells where, and after a while
// the program ends: otherwise only switching off the console would help.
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

void Report(int seconds)
{
   Ps3Log("\n[watch] no sign of life for %d s\n", seconds);
#ifdef PS3_PROFILE
   Ps3ZonePrintOpen();
#endif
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

void Watch(void *)
{
   u32 alive = s_alive;
   int seconds = 0;
   while (s_running)
   {
      sysSleep(1);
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

extern "C" void Ps3WatchStart(void)
{
   sys_ppu_thread_stack_t stack;
   if (sysThreadGetStackInformation(&stack) != 0)
      return;
   u64 frame;
   __asm__ volatile("mr %0,1" : "=r"(frame));
   s_outer = Stack(frame);
   s_lowest = (u64)stack.addr + 4096;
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
