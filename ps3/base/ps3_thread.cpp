#include "ps3_thread.h"

#include <ppu-lv2.h>
#include <sys/cond.h>
#include <sys/mutex.h>
#include <sys/systime.h>
#include <sys/thread.h>

namespace ps3
{
namespace
{

enum : uint32_t
{
   kNew,
   kCreating,
   kReady
};

// Runs create() once, also when several threads arrive at the same time.
template <class tCreate>
void Once(volatile uint32_t &state, tCreate create)
{
   if (__atomic_load_n(&state, __ATOMIC_ACQUIRE) == kReady)
      return;
   uint32_t expected = kNew;
   if (__atomic_compare_exchange_n(&state, &expected, (uint32_t)kCreating, false, __ATOMIC_ACQUIRE,
          __ATOMIC_ACQUIRE))
   {
      create();
      __atomic_store_n(&state, (uint32_t)kReady, __ATOMIC_RELEASE);
      return;
   }
   while (__atomic_load_n(&state, __ATOMIC_ACQUIRE) != kReady)
      sysUsleep(30);
}

} // namespace

static_assert(sizeof(sys_lwmutex_t) <= 32, "lock storage is too small");
static_assert(sizeof(sys_lwcond_t) <= 16, "condition storage is too small");

void cLock::Create()
{
   Once(m_state, [this] {
      sys_lwmutex_attr_t attributes = {};
      attributes.attr_protocol = SYS_LWMUTEX_PROTOCOL_PRIO;
      attributes.attr_recursive = m_recursive ? SYS_LWMUTEX_ATTR_RECURSIVE : SYS_LWMUTEX_ATTR_NOT_RECURSIVE;
      attributes.name[0] = 'l';
      sysLwMutexCreate((sys_lwmutex_t *)m_storage, &attributes);
   });
}

cLock::~cLock()
{
   if (m_state == kReady)
      sysLwMutexDestroy((sys_lwmutex_t *)m_storage);
   m_state = kNew;
}

void cLock::Lock()
{
   Create();
   sysLwMutexLock((sys_lwmutex_t *)m_storage, 0);
}

bool cLock::TryLock()
{
   Create();
   return sysLwMutexTryLock((sys_lwmutex_t *)m_storage) == 0;
}

void cLock::Unlock()
{
   sysLwMutexUnlock((sys_lwmutex_t *)m_storage);
}

void *cLock::Native()
{
   Create();
   return m_storage;
}

cCondition::~cCondition()
{
   if (m_state == kReady)
      sysLwCondDestroy((sys_lwcond_t *)m_storage);
   m_state = kNew;
}

bool cCondition::Wait(cLock &lock, uint64_t microseconds)
{
   // The system binds a condition to one lock, as the C++ standard asks of
   // everybody who waits at the same time.
   Once(m_state, [this, &lock] {
      sys_lwcond_attr_t attributes = {};
      attributes.name[0] = 'c';
      sysLwCondCreate((sys_lwcond_t *)m_storage, (sys_lwmutex_t *)lock.Native(), &attributes);
   });
   return sysLwCondWait((sys_lwcond_t *)m_storage, microseconds) == 0;
}

void cCondition::NotifyOne()
{
   if (__atomic_load_n(&m_state, __ATOMIC_ACQUIRE) == kReady)
      sysLwCondSignal((sys_lwcond_t *)m_storage);
}

void cCondition::NotifyAll()
{
   if (__atomic_load_n(&m_state, __ATOMIC_ACQUIRE) == kReady)
      sysLwCondSignalAll((sys_lwcond_t *)m_storage);
}

void Sleep(uint64_t microseconds)
{
   sysUsleep((uint32_t)microseconds);
}

uint64_t CurrentThread()
{
   sys_ppu_thread_t thread = 0;
   sysThreadGetId(&thread);
   return thread;
}

void Yield()
{
   sysThreadYield();
}

uint64_t StartThread(void (*entry)(void *), void *argument, int priority, uint32_t stack, const char *name)
{
   sys_ppu_thread_t thread = 0;
   if (sysThreadCreate(&thread, entry, argument, priority, stack, THREAD_JOINABLE, (char *)name) != 0)
      return 0;
   return thread;
}

void JoinThread(uint64_t thread)
{
   u64 result;
   sysThreadJoin(thread, &result);
}

void DetachThread(uint64_t thread)
{
   sysThreadDetach(thread);
}

} // namespace ps3

#include <thread>

void std::thread::Run(void *argument)
{
   auto *work = (std::function<void()> *)argument;
   (*work)();
   delete work;
   sysThreadExit(0);
}
