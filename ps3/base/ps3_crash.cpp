// Crash report and call chains.
#include "ps3_base.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <lv2/process.h>
#include <sys/dbg.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sysmodule/sysmodule.h>

extern "C" char __executable_start[] __attribute__((weak));
extern "C" char etext[] __attribute__((weak));

namespace
{

// The program's own code lies below this address, its data and heap too.
constexpr uint64_t kLowestCode = 0x10000;
constexpr uint64_t kHighestAddress = 0xD0000000;

bool ValidStack(uint64_t address)
{
   return address >= 0x10000 && address < kHighestAddress && !(address & 15);
}

void PrintChain(uint64_t stack)
{
   char line[512];
   int length = snprintf(line, sizeof(line), "[crash] chain:");
   for (int i = 0; i < 40 && ValidStack(stack); ++i)
   {
      const uint64_t next = *(const uint64_t *)stack;
      if (next <= stack || !ValidStack(next))
         break;
      const uint32_t returnAddress = (uint32_t) * (const uint64_t *)(next + 16);
      if (returnAddress < kLowestCode)
         break;
      length += snprintf(line + length, sizeof(line) - length, " %08x", returnAddress);
      if (length > 440)
      {
         Ps3Log("%s\n", line);
         length = snprintf(line, sizeof(line), "[crash] chain:");
      }
      stack = next;
   }
   Ps3Log("%s\n", line);
}

void OnException(u64 cause, sys_ppu_thread_t thread, u64 dar)
{
   static sys_dbg_ppu_thread_context_t context;
   char name[32] = "?";
   sysDbgGetPPUThreadName(thread, name);
   Ps3Log("\n[crash] thread %s (%llx), cause %llx, address %08llx\n", name,
      (unsigned long long)thread, (unsigned long long)cause, (unsigned long long)dar);
   memset(&context, 0, sizeof(context));
   if (sysDbgReadPPUThreadContext(thread, &context) == 0)
   {
      Ps3Log("[crash] pc %08x lr %08x ctr %08x cr %08x\n",
         context.pc, context.lr, context.ctr, context.cr);
      for (int i = 0; i < 32; i += 4)
         Ps3Log("[crash] r%-2d %016llx %016llx %016llx %016llx\n", i,
            (unsigned long long)context.gpr[i], (unsigned long long)context.gpr[i + 1],
            (unsigned long long)context.gpr[i + 2], (unsigned long long)context.gpr[i + 3]);
      PrintChain(context.gpr[1]);
   }
   Ps3LogFlush();
   sysSleep(1);
   sysProcessExit(1);
}

} // namespace

extern "C" void Ps3CrashInit(void)
{
   if (sysModuleLoad(SYSMODULE_LV2DBG) != 0)
      return;
   if (sysDbgInitializePPUExceptionHandler(100) != 0)
      return;
   sysDbgRegisterPPUExceptionHandler(OnException, 0);
}

extern "C" void Ps3Backtrace(const char *reason)
{
   uint64_t stack;
   __asm__ volatile("mr %0,1" : "=r"(stack));
   Ps3Log("[crash] %s\n", reason);
   PrintChain(stack);
}

extern "C" void Ps3Fatal(const char *format, ...)
{
   char text[512];
   va_list arguments;
   va_start(arguments, format);
   vsnprintf(text, sizeof(text), format, arguments);
   va_end(arguments);
   Ps3Backtrace(text);
   Ps3LogFlush();
   sysProcessExit(1);
   for (;;)
      ;
}
