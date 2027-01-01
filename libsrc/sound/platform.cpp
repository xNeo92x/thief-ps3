#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include <sndplatform.h>

#ifdef DARK_PLATFORM_PS3
// No threads here: the mixer calls SndRunTimers() with every frame. To end a
// thread takes up to one of its periods, and it happened at the end of every
// fade: a frame of 20 to 40 ms.
namespace {
struct Timer { uint32 id, period, next; SndTimerCallback callback; void *user; };
std::vector<Timer> g_timers;
uint32 g_nextTimer = 1;
}

uint32 SndStartPeriodicTimer(uint32 period, SndTimerCallback callback, void *user)
{
   period = std::max<uint32>(period, 1);
   g_timers.push_back({g_nextTimer, period, SndTimeMs() + period, callback, user});
   return g_nextTimer++;
}

void SndEndPeriodicTimer(uint32 id)
{
   g_timers.erase(std::remove_if(g_timers.begin(), g_timers.end(),
      [id](const Timer &timer) { return timer.id == id; }), g_timers.end());
}

void SndRunTimers(void)
{
   const uint32 now = SndTimeMs();
   for (size_t i = 0; i < g_timers.size(); ++i)
   {
      const uint32 id = g_timers[i].id;
      // A call for every period that is over. It may end the timer.
      while (i < g_timers.size() && g_timers[i].id == id && static_cast<int32>(now - g_timers[i].next) >= 0)
      {
         g_timers[i].next += g_timers[i].period;
         g_timers[i].callback(g_timers[i].user);
      }
   }
}
#else
namespace {
struct Timer { std::atomic<bool> active{true}; std::thread thread; };
std::mutex g_mutex;
std::unordered_map<uint32, Timer *> g_timers;
std::atomic<uint32> g_nextTimer{1};
}

uint32 SndStartPeriodicTimer(uint32 period, SndTimerCallback callback, void *user)
{
   Timer *timer = new Timer;
   uint32 id = g_nextTimer++;
   timer->thread = std::thread([timer, period, callback, user] {
      while (timer->active) {
         std::this_thread::sleep_for(std::chrono::milliseconds(std::max<uint32>(period, 1)));
         if (timer->active) callback(user);
      }
   });
   std::lock_guard<std::mutex> lock(g_mutex); g_timers[id] = timer; return id;
}

void SndEndPeriodicTimer(uint32 id)
{
   Timer *timer = nullptr;
   { std::lock_guard<std::mutex> lock(g_mutex); auto it = g_timers.find(id);
     if (it == g_timers.end()) return; timer = it->second; g_timers.erase(it); }
   timer->active = false;
   if (timer->thread.joinable() && timer->thread.get_id() != std::this_thread::get_id()) timer->thread.join();
   else if (timer->thread.joinable()) timer->thread.detach();
   delete timer;
}
#endif

uint32 SndTimeMs(void)
{
   using namespace std::chrono;
   return static_cast<uint32>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void SndStopPeriodicTimer(uint32 id, uint32) { SndEndPeriodicTimer(id); }

void SndPrioritizeStreamingThread(void) {}
