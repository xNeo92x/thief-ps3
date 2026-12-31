// System events and memory information.
#include "ps3_base.h"

#include <sys/memory.h>
#include <sysutil/sysutil.h>

namespace
{

volatile bool s_exit;
volatile bool s_menu;

void OnSystemEvent(u64 status, u64, void *)
{
   switch (status)
   {
      case SYSUTIL_EXIT_GAME:
         s_exit = true;
         break;
      case SYSUTIL_MENU_OPEN:
         s_menu = true;
         break;
      case SYSUTIL_MENU_CLOSE:
         s_menu = false;
         break;
   }
}

struct sMemoryInfo
{
   u32 total;
   u32 available;
};

} // namespace

extern "C" void Ps3SystemInit(void)
{
   sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, OnSystemEvent, NULL);
}

extern "C" int Ps3SystemPoll(void)
{
   sysUtilCheckCallback();
   return !s_exit;
}

extern "C" int Ps3SystemMenuOpen(void)
{
   return s_menu;
}

extern "C" uint32_t Ps3FreeMemory(void)
{
   sMemoryInfo info = {0, 0};
   lv2syscall1(352, (u64)&info);
   return info.available;
}
