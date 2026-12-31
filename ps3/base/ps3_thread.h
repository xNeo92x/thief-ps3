// Locks and threads for the C++ library. The PS3's libstdc++ is built without
// thread support: std::mutex, std::condition_variable and starting a
// std::thread do not exist there. The headers in ps3/include add them.
#ifndef PS3_THREAD_H
#define PS3_THREAD_H

#include <chrono>
#include <functional>
#include <memory>
#include <utility>

#include <stdint.h>

namespace ps3
{

// A lock of the system library, created at its first use, so that global
// objects need no construction order.
class cLock
{
public:
   constexpr explicit cLock(bool recursive) : m_recursive(recursive) {}
   ~cLock();
   cLock(const cLock &) = delete;
   cLock &operator=(const cLock &) = delete;

   void Lock();
   bool TryLock();
   void Unlock();
   void *Native();

private:
   void Create();

   alignas(16) uint64_t m_storage[4]{};
   volatile uint32_t m_state{};
   bool m_recursive;
};

class cCondition
{
public:
   constexpr cCondition() = default;
   ~cCondition();
   cCondition(const cCondition &) = delete;
   cCondition &operator=(const cCondition &) = delete;

   // The lock must be held. False after a timeout. 0 us: no timeout.
   bool Wait(cLock &lock, uint64_t microseconds);
   void NotifyOne();
   void NotifyAll();

private:
   alignas(16) uint64_t m_storage[2]{};
   volatile uint32_t m_state{};
};

void Sleep(uint64_t microseconds);
uint64_t CurrentThread();
void Yield();
// 0 is the highest priority of a program's thread, 3071 the lowest. The main
// thread runs at 1001.
uint64_t StartThread(void (*entry)(void *), void *argument, int priority, uint32_t stack, const char *name);
void JoinThread(uint64_t thread);
void DetachThread(uint64_t thread);

} // namespace ps3

#endif // PS3_THREAD_H
