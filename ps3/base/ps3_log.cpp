// Log ring buffer, its output thread and the remote console.
#include "ps3_base.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <net/net.h>
#include <net/poll.h>
#include <net/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/file.h>
#include <sys/mutex.h>
#include <sys/systime.h>
#include <sys/thread.h>
#include <sys/tty.h>
#include <sysmodule/sysmodule.h>

extern "C" void Ps3StdioHook(int on);

namespace
{

constexpr uint32_t kRingSize = 512 * 1024; // power of two
constexpr uint32_t kRingMask = kRingSize - 1;
constexpr int kLineCount = 32;
constexpr int kLineSize = 512;

char s_ring[kRingSize];
// Bytes ever written. The readers keep their own positions.
volatile uint64_t s_head;
volatile uint64_t s_ttyPos;
volatile uint64_t s_filePos;
uint64_t s_socketPos;

sys_lwmutex_t s_ringLock;
sys_lwmutex_t s_lineLock;
bool s_ready;
volatile bool s_run;
sys_ppu_thread_t s_thread;

int s_file = -1;
int s_listener = -1;
int s_client = -1;

char s_lines[kLineCount][kLineSize];
unsigned s_lineHead, s_lineTail;
char s_partial[kLineSize];
size_t s_partialLength;

class cLock
{
public:
   explicit cLock(sys_lwmutex_t &lock) : m_lock(lock) { sysLwMutexLock(&m_lock, 0); }
   ~cLock() { sysLwMutexUnlock(&m_lock); }

private:
   sys_lwmutex_t &m_lock;
};

// Continuous piece of the ring from the given position on.
uint32_t RingPiece(uint64_t &position, const char **data, uint32_t limit)
{
   const uint64_t head = s_head;
   if (head - position > kRingSize)
      position = head - kRingSize;
   uint32_t length = (uint32_t)(head - position);
   const uint32_t offset = (uint32_t)position & kRingMask;
   if (length > kRingSize - offset)
      length = kRingSize - offset;
   if (length > limit)
      length = limit;
   *data = s_ring + offset;
   return length;
}

void PumpTty()
{
   for (;;)
   {
      const char *data;
      uint64_t position = s_ttyPos;
      const uint32_t length = RingPiece(position, &data, 4096);
      if (!length)
      {
         s_ttyPos = position;
         return;
      }
      u32 written = 0;
      sysTtyWrite(0, data, length, &written);
      s_ttyPos = position + length;
   }
}

void PumpFile()
{
   if (s_file < 0)
   {
      s_filePos = s_head;
      return;
   }
   bool wrote = false;
   for (;;)
   {
      const char *data;
      uint64_t position = s_filePos;
      const uint32_t length = RingPiece(position, &data, 65536);
      if (!length)
      {
         s_filePos = position;
         break;
      }
      u64 written = 0;
      if (sysLv2FsWrite(s_file, data, length, &written))
      {
         s_filePos = s_head;
         break;
      }
      s_filePos = position + length;
      wrote = true;
   }
   if (wrote)
      sysLv2FsFsync(s_file);
}

void AddLine(const char *text, size_t length)
{
   while (length && (text[length - 1] == '\r' || text[length - 1] == ' '))
      --length;
   if (!length)
      return;
   cLock lock(s_lineLock);
   if (s_lineHead - s_lineTail >= (unsigned)kLineCount)
      return;
   char *line = s_lines[s_lineHead % kLineCount];
   if (length >= (size_t)kLineSize)
      length = kLineSize - 1;
   memcpy(line, text, length);
   line[length] = 0;
   ++s_lineHead;
}

void CloseClient()
{
   if (s_client >= 0)
      close(s_client);
   s_client = -1;
   s_partialLength = 0;
}

void OpenListener()
{
   s_listener = socket(AF_INET, SOCK_STREAM, 0);
   if (s_listener < 0)
      return;
   int one = 1;
   setsockopt(s_listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
   setsockopt(s_listener, SOL_SOCKET, SO_NBIO, &one, sizeof(one));
   struct sockaddr_in address;
   memset(&address, 0, sizeof(address));
   address.sin_family = AF_INET;
   address.sin_port = htons(PS3_CONSOLE_PORT);
   address.sin_addr.s_addr = htonl(INADDR_ANY);
   if (bind(s_listener, (struct sockaddr *)&address, sizeof(address)) < 0 ||
       listen(s_listener, 1) < 0)
   {
      close(s_listener);
      s_listener = -1;
   }
}

void PumpSocket()
{
   if (s_listener < 0)
      return;
   const int incoming = accept(s_listener, NULL, NULL);
   if (incoming >= 0)
   {
      // The latest PC wins: a console left behind by a broken connection
      // must not keep the port.
      CloseClient();
      s_client = incoming;
      int one = 1;
      setsockopt(s_client, SOL_SOCKET, SO_NBIO, &one, sizeof(one));
      setsockopt(s_client, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
      s_socketPos = 0;
   }
   if (s_client < 0)
      return;

   for (;;)
   {
      const char *data;
      const uint32_t length = RingPiece(s_socketPos, &data, 8192);
      if (!length)
         break;
      const int sent = send(s_client, data, length, 0);
      if (sent <= 0)
      {
         if (sent < 0 && net_errno != NET_EWOULDBLOCK)
            CloseClient();
         break;
      }
      s_socketPos += sent;
   }

   while (s_client >= 0)
   {
      char buffer[512];
      const int length = recv(s_client, buffer, sizeof(buffer), 0);
      if (length < 0)
      {
         if (net_errno != NET_EWOULDBLOCK)
            CloseClient();
         break;
      }
      if (!length)
      {
         CloseClient();
         break;
      }
      for (int i = 0; i < length; ++i)
      {
         if (buffer[i] == '\n')
         {
            AddLine(s_partial, s_partialLength);
            s_partialLength = 0;
         }
         else if (s_partialLength < sizeof(s_partial))
            s_partial[s_partialLength++] = buffer[i];
      }
   }
}

void LogThread(void *)
{
   unsigned round = 0;
   while (s_run)
   {
      PumpTty();
      PumpSocket();
      // The disk gets larger, rarer pieces.
      if (++round % 32 == 0 || s_head - s_filePos > kRingSize / 4)
         PumpFile();
      sysUsleep(8000);
   }
   sysThreadExit(0);
}

} // namespace

extern "C" void Ps3LogInit(const char *logFile)
{
   if (s_ready)
      return;
   sys_lwmutex_attr_t attributes;
   memset(&attributes, 0, sizeof(attributes));
   attributes.attr_protocol = SYS_LWMUTEX_PROTOCOL_PRIO;
   attributes.attr_recursive = SYS_LWMUTEX_ATTR_RECURSIVE;
   sysLwMutexCreate(&s_ringLock, &attributes);
   sysLwMutexCreate(&s_lineLock, &attributes);

   if (logFile)
      sysLv2FsOpen(logFile, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &s_file, 0666, NULL, 0);

   sysModuleLoad(SYSMODULE_NET);
   if (netInitialize() == 0)
      OpenListener();

   s_ready = true;
   s_run = true;
   Ps3StdioHook(1);
   setvbuf(stdout, NULL, _IOLBF, 1024);
   setvbuf(stderr, NULL, _IOLBF, 1024);

   static char name[] = "ps3 log";
   sysThreadCreate(&s_thread, LogThread, NULL, 200, 32 * 1024, THREAD_JOINABLE, name);
}

extern "C" void Ps3LogShutdown(void)
{
   if (!s_ready)
      return;
   Ps3LogFlush();
   s_run = false;
   u64 result;
   sysThreadJoin(s_thread, &result);
   Ps3StdioHook(0);
   PumpTty();
   PumpFile();
   CloseClient();
   if (s_listener >= 0)
      close(s_listener);
   s_listener = -1;
   if (s_file >= 0)
      sysLv2FsClose(s_file);
   s_file = -1;
   s_ready = false;
}

extern "C" void Ps3LogWrite(const char *text, size_t length)
{
   if (!s_ready)
   {
      u32 written;
      sysTtyWrite(0, text, (u32)length, &written);
      return;
   }
   cLock lock(s_ringLock);
   while (length)
   {
      const uint32_t offset = (uint32_t)s_head & kRingMask;
      size_t piece = kRingSize - offset;
      if (piece > length)
         piece = length;
      memcpy(s_ring + offset, text, piece);
      __asm__ volatile("lwsync" : : : "memory");
      s_head = s_head + piece;
      text += piece;
      length -= piece;
   }
}

extern "C" void Ps3Log(const char *format, ...)
{
   char text[1024];
   va_list arguments;
   va_start(arguments, format);
   int length = vsnprintf(text, sizeof(text), format, arguments);
   va_end(arguments);
   if (length < 0)
      return;
   if (length >= (int)sizeof(text))
      length = sizeof(text) - 1;
   Ps3LogWrite(text, (size_t)length);
}

extern "C" void Ps3LogFlush(void)
{
   if (!s_ready)
      return;
   const uint64_t target = s_head;
   // The file follows within a quarter second.
   for (int i = 0; i < 100 && (s_ttyPos < target || s_filePos < target ||
                               (s_client >= 0 && s_socketPos < target)); ++i)
      sysUsleep(5000);
}

extern "C" int Ps3ConsoleRead(char *line, size_t size)
{
   if (!s_ready || s_lineHead == s_lineTail || !size)
      return 0;
   cLock lock(s_lineLock);
   if (s_lineHead == s_lineTail)
      return 0;
   strncpy(line, s_lines[s_lineTail % kLineCount], size - 1);
   line[size - 1] = 0;
   ++s_lineTail;
   return 1;
}

extern "C" int Ps3ConsoleConnected(void)
{
   return s_client >= 0;
}
