// How long the parts of a frame take. Only in builds with the CMake option
// PS3_PROFILE: there the engine's Tracy macros (ps3/profile/tracy) lead here.
//
//   PS3_BUILD=build-profile tools/ps3/build.sh thief2
//
// The console command "!zones [seconds] [ms]" measures and prints the tree of
// zones: the mean of all frames and the longest frame, without zones shorter
// than the second number. "!hitches ms" writes a line for every frame that
// takes longer than this: the zones that took longer than they usually do.
#ifndef PS3_PROFILE_H
#define PS3_PROFILE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Only the thread that runs the engine's frames is measured.
void Ps3ZoneBegin(const char *name);
// Gives the innermost zone another name.
void Ps3ZoneRename(const char *name);
void Ps3ZoneEnd(void);
// Ends the zone with this name and everything that is still open inside it.
void Ps3ZoneEndName(const char *name);

void Ps3ZoneCommand(const char *arguments);
void Ps3ZoneHitches(const char *arguments);
// Logs in which zones the thread is at the moment.
void Ps3ZonePrintOpen(void);

// The engine's thread got a block of memory or gave one back.
void Ps3MemoryGiven(size_t size, uint64_t start);
void Ps3MemoryFreed(uint64_t start);

// For our own code: nothing in other builds.
#ifdef PS3_PROFILE
#define PS3_ZONE(name) Ps3ZoneBegin(name)
#define PS3_ZONE_END() Ps3ZoneEnd()
#define PS3_MEMORY_BEGIN() const uint64_t ps3Start = __builtin_ppc_get_timebase()
#define PS3_MEMORY_GIVEN(size) Ps3MemoryGiven(size, ps3Start)
#define PS3_MEMORY_FREED(block) ((block) ? Ps3MemoryFreed(ps3Start) : (void)0)
#else
#define PS3_ZONE(name) ((void)0)
#define PS3_ZONE_END() ((void)0)
#define PS3_MEMORY_BEGIN() ((void)0)
#define PS3_MEMORY_GIVEN(size) ((void)0)
#define PS3_MEMORY_FREED(block) ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#if defined(__cplusplus) && defined(PS3_PROFILE)
// For things that are too small and too frequent for a zone: "!zones" also
// prints how often they are done per frame and how long that takes, wherever
// they are called from.
struct sPs3Counter
{
   const char *name;
   uint32_t calls;
   uint64_t ticks;
   sPs3Counter *next;
   bool known;
};
void Ps3CounterAdd(sPs3Counter *counter);

class cPs3CountScope
{
public:
   explicit cPs3CountScope(sPs3Counter &counter) : m_counter(counter)
   {
      if (!counter.known)
         Ps3CounterAdd(&counter);
      ++counter.calls;
      Start();
   }
   ~cPs3CountScope() { Stop(); }
   void Start()
   {
      m_start = __builtin_ppc_get_timebase();
      m_runs = true;
   }
   void Stop()
   {
      if (m_runs)
         m_counter.ticks += __builtin_ppc_get_timebase() - m_start;
      m_runs = false;
   }

private:
   sPs3Counter &m_counter;
   uint64_t m_start;
   bool m_runs;
};
#define PS3_COUNT(name)                                                                                               \
   static sPs3Counter ps3Counter = {name};                                                                            \
   cPs3CountScope ps3Count(ps3Counter)
#else
#define PS3_COUNT(name) ((void)0)
#endif

#endif // PS3_PROFILE_H
