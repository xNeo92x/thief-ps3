// Basic services of the PS3 port: time, log, remote console, crash report.
//
// Plain C interface: the engine's C files use it, too.
#ifndef PS3_BASE_H
#define PS3_BASE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---- Title ------------------------------------------------------------------

#define PS3_TITLE_ID "THGD00001"
#define PS3_GAME_DIR "/dev_hdd0/game/" PS3_TITLE_ID
#define PS3_USR_DIR PS3_GAME_DIR "/USRDIR"

// ---- Time -------------------------------------------------------------------

#define PS3_TIMEBASE_HZ 79800000u

// Raw time base (79.8 MHz). A read can return a zero low half on the Cell.
static inline uint64_t Ps3Ticks(void)
{
   uint64_t t;
   __asm__ volatile("1: mftb %0\n cmpwi 7,%0,0\n beq- 7,1b\n" : "=r"(t) : : "cr7");
   return t;
}

static inline uint32_t Ps3TicksToUs(uint64_t ticks)
{
   return (uint32_t)(ticks * 1000000ull / PS3_TIMEBASE_HZ);
}

static inline float Ps3TicksToMs(uint64_t ticks)
{
   return (float)ticks * (1000.0f / PS3_TIMEBASE_HZ);
}

// ---- Log and remote console ---------------------------------------------------

// Everything written to stdout and stderr and by Ps3Log goes to a ring buffer.
// A thread passes it on to the TTY (RPCS3 writes that to TTY.log), to a file
// and to a PC connected to the console port (tools/ps3/console.py).
#define PS3_CONSOLE_PORT 9460

void Ps3LogInit(const char *logFile);
void Ps3LogShutdown(void);
void Ps3Log(const char *format, ...) __attribute__((format(printf, 1, 2)));
void Ps3LogWrite(const char *text, size_t length);
// Waits until everything logged so far has left the ring buffer.
void Ps3LogFlush(void);

// Next command line received from the PC. Returns 0 if there is none.
int Ps3ConsoleRead(char *line, size_t size);
// 1 while a PC is connected.
int Ps3ConsoleConnected(void);

// ---- Crash report -------------------------------------------------------------

// Logs registers and the call chain when a thread fails.
// tools/ps3/addr2line.sh turns the addresses into source lines.
void Ps3CrashInit(void);
// Logs the call chain of the calling thread.
void Ps3Backtrace(const char *reason);
// Logs the reason and the call chain, then leaves the program.
void Ps3Fatal(const char *format, ...) __attribute__((noreturn, format(printf, 1, 2)));

// ---- Watching the engine's thread -----------------------------------------------

// Calls a function on a stack that the caller provides. It outlives the thread.
void Ps3CallOnStack(void (*function)(void), void *stack, size_t size);
// To be called by that thread in its outermost function, with the lowest address of its
// stack. Without a sign of life for 15 s its call chain is logged, and after 60 s the
// program ends. tools/ps3/addr2line.sh turns the addresses into source lines.
void Ps3WatchStart(void *stack);
void Ps3WatchStop(void);
// To be called by another thread when that one has ended without Ps3WatchStop(): logs
// where it was.
void Ps3WatchEnded(void);
// For every picture and every piece of a file.
void Ps3WatchAlive(void);

// ---- System -------------------------------------------------------------------

// Handles system events. Returns 0 once the user wants to leave the program.
int Ps3SystemPoll(void);
// 1 while the system menu covers the game.
int Ps3SystemMenuOpen(void);
void Ps3SystemInit(void);
// Free main memory for the program in bytes.
uint32_t Ps3FreeMemory(void);
#ifdef PS3_FIND_LEAKS
void Ps3PrintLeaks(int all);
#endif

#ifdef __cplusplus
}
#endif

#endif // PS3_BASE_H
