// Sends stdout and stderr of the C library to the log.
// A C file of its own: newlib's syscall table does not compile as C++.
#include "ps3_base.h"

#include <sys/reent.h>
#include <sys/syscalls.h>
#include <unistd.h>

static _ssize_t (*s_oldWrite)(struct _reent *, int, const void *, size_t);

static _ssize_t WriteHook(struct _reent *r, int fd, const void *data, size_t length)
{
   if (fd == STDOUT_FILENO || fd == STDERR_FILENO)
   {
      Ps3LogWrite((const char *)data, length);
      return (_ssize_t)length;
   }
   return s_oldWrite(r, fd, data, length);
}

void Ps3StdioHook(int on)
{
   if (on && !s_oldWrite)
   {
      s_oldWrite = __syscalls.write_r;
      __syscalls.write_r = WriteHook;
   }
   else if (!on && s_oldWrite)
   {
      __syscalls.write_r = s_oldWrite;
      s_oldWrite = 0;
   }
}
