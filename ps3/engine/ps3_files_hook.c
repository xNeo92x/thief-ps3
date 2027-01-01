// Puts the functions of ps3_files.h into the C library's table of system
// calls. A C file of its own: newlib's table does not compile as C++.
#include "ps3_files.h"
#include "ps3_ahead.h"

#include <ps3_base.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/reent.h>
#include <sys/stat.h>
#include <sys/syscalls.h>

#define PATH_SIZE 1024
// Block size reported to stdio: its buffer has the same size.
#define STREAM_BUFFER 32768

static struct __syscalls_t s_old;

// Archives are read through ps3_ahead.h. They are open in the system, too, but
// it is never asked for their data.
#define DESCRIPTORS 256
static struct
{
   int file; // number of the archive + 1
   long long position;
} s_archive[DESCRIPTORS];

static int Fail(struct _reent *r, int error)
{
   r->_errno = error;
   return -1;
}

static int OpenHook(struct _reent *r, const char *file, int flags, int mode)
{
   char path[PATH_SIZE];
   const int state = Ps3FilesResolve(file, path, sizeof(path));
   if (state == kPs3FileMissing && !(flags & O_CREAT))
      return Fail(r, ENOENT);
   const int fd = s_old.open_r(r, path, flags, mode);
   if (fd >= 0 && state == kPs3FileMissing)
      Ps3FilesAdded(path, 0);
   if (fd >= 0 && fd < DESCRIPTORS)
   {
      s_archive[fd].file = (flags & O_ACCMODE) == O_RDONLY ? Ps3AheadFile(path) + 1 : 0;
      s_archive[fd].position = 0;
   }
   return fd;
}

static int CloseHook(struct _reent *r, int fd)
{
   if (fd >= 0 && fd < DESCRIPTORS)
      s_archive[fd].file = 0;
   return s_old.close_r(r, fd);
}

static long long Seek(struct _reent *r, int fd, long long position, int whence)
{
   const int file = s_archive[fd].file - 1;
   if (whence == SEEK_CUR)
      position += s_archive[fd].position;
   else if (whence == SEEK_END)
      position += (long long)Ps3AheadSize(file);
   if (position < 0)
      return Fail(r, EINVAL);
   s_archive[fd].position = position;
   return position;
}

static _off_t SeekHook(struct _reent *r, int fd, _off_t position, int whence)
{
   if (fd >= 0 && fd < DESCRIPTORS && s_archive[fd].file)
      return (_off_t)Seek(r, fd, position, whence);
   return s_old.lseek_r(r, fd, position, whence);
}

static _off64_t Seek64Hook(struct _reent *r, int fd, _off64_t position, int whence)
{
   if (fd >= 0 && fd < DESCRIPTORS && s_archive[fd].file)
      return Seek(r, fd, position, whence);
   return s_old.lseek64_r(r, fd, position, whence);
}

static _ssize_t ReadHook(struct _reent *r, int fd, void *data, size_t length)
{
   Ps3WatchAlive(); // loading a level takes longer than any picture
   if (fd >= 0 && fd < DESCRIPTORS && s_archive[fd].file)
   {
      const long bytes = Ps3AheadRead(s_archive[fd].file - 1, s_archive[fd].position, data, length);
      if (bytes < 0)
         return Fail(r, EIO);
      s_archive[fd].position += bytes;
      return bytes;
   }
   return s_old.read_r(r, fd, data, length);
}

static int StatHook(struct _reent *r, const char *file, struct stat *st)
{
   char path[PATH_SIZE];
   if (Ps3FilesResolve(file, path, sizeof(path)) == kPs3FileMissing)
      return Fail(r, ENOENT);
   return s_old.stat_r(r, path, st);
}

static int FstatHook(struct _reent *r, int fd, struct stat *st)
{
   const int result = s_old.fstat_r(r, fd, st);
   if (result == 0 && fd > 2)
      st->st_blksize = STREAM_BUFFER;
   return result;
}

static int UnlinkHook(struct _reent *r, const char *file)
{
   char path[PATH_SIZE];
   if (Ps3FilesResolve(file, path, sizeof(path)) == kPs3FileMissing)
      return Fail(r, ENOENT);
   const int result = s_old.unlink_r(r, path);
   if (result == 0)
      Ps3FilesRemoved(path);
   return result;
}

static int RenameHook(struct _reent *r, const char *from, const char *to)
{
   char source[PATH_SIZE], target[PATH_SIZE];
   const int state = Ps3FilesResolve(from, source, sizeof(source));
   if (state == kPs3FileMissing)
      return Fail(r, ENOENT);
   // The system does not replace an existing file.
   if (Ps3FilesResolve(to, target, sizeof(target)) == kPs3FileExists && strcmp(source, target))
      s_old.unlink_r(r, target);
   const int result = s_old.rename_r(r, source, target);
   if (result == 0)
   {
      Ps3FilesRemoved(source);
      Ps3FilesAdded(target, state == kPs3FileDirectory);
   }
   return result;
}

static int MkdirHook(struct _reent *r, const char *name, mode_t mode)
{
   char path[PATH_SIZE];
   const int state = Ps3FilesResolve(name, path, sizeof(path));
   if (state == kPs3FileExists || state == kPs3FileDirectory)
      return Fail(r, EEXIST);
   const int result = s_old.mkdir_r(r, path, mode);
   if (result == 0)
      Ps3FilesAdded(path, 1);
   return result;
}

static int RmdirHook(struct _reent *r, const char *name)
{
   char path[PATH_SIZE];
   if (Ps3FilesResolve(name, path, sizeof(path)) == kPs3FileMissing)
      return Fail(r, ENOENT);
   const int result = s_old.rmdir_r(r, path);
   if (result == 0)
      Ps3FilesRemoved(path);
   return result;
}

static DIR *OpendirHook(struct _reent *r, const char *name)
{
   char path[PATH_SIZE];
   if (Ps3FilesResolve(name, path, sizeof(path)) == kPs3FileMissing)
   {
      r->_errno = ENOENT;
      return NULL;
   }
   return s_old.opendir_r(r, path);
}

static int ChdirHook(struct _reent *r, const char *name)
{
   return Ps3FilesChangeDirectory(name) == 0 ? 0 : Fail(r, ENOENT);
}

static char *GetcwdHook(struct _reent *r, char *buffer, size_t size)
{
   const char *current = Ps3FilesCurrentDirectory();
   if (!buffer || strlen(current) >= size)
   {
      r->_errno = ERANGE;
      return NULL;
   }
   return strcpy(buffer, current);
}

static int ChmodHook(struct _reent *r, const char *name, mode_t mode)
{
   char path[PATH_SIZE];
   if (Ps3FilesResolve(name, path, sizeof(path)) == kPs3FileMissing)
      return Fail(r, ENOENT);
   return s_old.chmod_r ? s_old.chmod_r(r, path, mode) : 0;
}

void Ps3FilesHook(void)
{
   s_old = __syscalls;
   __syscalls.open_r = OpenHook;
   __syscalls.close_r = CloseHook;
   __syscalls.read_r = ReadHook;
   __syscalls.lseek_r = SeekHook;
   __syscalls.lseek64_r = Seek64Hook;
   __syscalls.stat_r = StatHook;
   __syscalls.stat64_r = StatHook;
   __syscalls.fstat_r = FstatHook;
   __syscalls.unlink_r = UnlinkHook;
   __syscalls.rename_r = RenameHook;
   __syscalls.mkdir_r = MkdirHook;
   __syscalls.rmdir_r = RmdirHook;
   __syscalls.opendir_r = OpendirHook;
   __syscalls.chdir_r = ChdirHook;
   __syscalls.getcwd_r = GetcwdHook;
   __syscalls.chmod_r = ChmodHook;
}
