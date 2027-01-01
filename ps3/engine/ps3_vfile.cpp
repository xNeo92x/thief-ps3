#include "ps3_vfile.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

namespace
{

constexpr uint32_t kFirst = 16384;     // read after a jump
constexpr uint32_t kMost = 262144;     // read at once: twice as much each time, if it goes on there
constexpr uint32_t kCollect = 1048576; // written at once

bool Inside(const VFILE *file)
{
   return file->at >= file->start && file->at - file->start < file->bytes;
}

// Reads the part of the file that begins at the next byte.
bool Fill(VFILE *file)
{
   // Who leaves out a little still goes through the file.
   const bool goesOn = file->bytes && file->at >= file->start && file->at - file->start <= 2 * file->bytes;
   file->wanted = !goesOn ? kFirst : file->wanted < kMost ? file->wanted * 2 : kMost;
   file->start = file->at;
   file->bytes = 0;
   if (lseek(file->descriptor, (off_t)file->at, SEEK_SET) < 0)
      return false;
   const ssize_t bytes = read(file->descriptor, file->window, file->wanted);
   if (bytes <= 0)
      return false;
   file->bytes = (uint32_t)bytes;
   return true;
}

// Writes the window. The next one begins at the next byte.
bool Flush(VFILE *file)
{
   const bool done = !file->bytes || (lseek(file->descriptor, (off_t)file->start, SEEK_SET) >= 0 &&
      write(file->descriptor, file->window, file->bytes) == (ssize_t)file->bytes);
   file->start = file->at;
   file->bytes = 0;
   return done;
}

} // namespace

VFILE *vfopen(const char *path, const char *mode)
{
   const bool writes = *mode == 'w';
   const int descriptor = open(path, writes ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0666);
   if (descriptor < 0)
      return NULL;
   const off_t length = writes ? 0 : lseek(descriptor, 0, SEEK_END);
   VFILE *file = (VFILE *)calloc(1, sizeof(VFILE));
   uint8_t *window = (uint8_t *)malloc(writes ? kCollect : kMost);
   if (length < 0 || !file || !window)
   {
      close(descriptor);
      free(file);
      free(window);
      return NULL;
   }
   file->descriptor = descriptor;
   file->writes = writes;
   file->window = window;
   file->length = (uint64_t)length;
   return file;
}

int vfclose(VFILE *file)
{
   if (!file)
      return -1;
   const bool done = !file->writes || Flush(file);
   const int result = close(file->descriptor);
   free(file->window);
   free(file);
   return done ? result : -1;
}

size_t vfread(void *to, size_t size, size_t count, VFILE *file)
{
   uint8_t *out = (uint8_t *)to;
   if (!size || count > SIZE_MAX / size || file->writes)
      return 0;
   size_t left = size * count;
   while (left && (Inside(file) || Fill(file)))
   {
      const uint32_t from = (uint32_t)(file->at - file->start);
      const size_t part = left < file->bytes - from ? left : file->bytes - from;
      memcpy(out, file->window + from, part);
      file->at += part;
      out += part;
      left -= part;
   }
   return (size_t)(out - (uint8_t *)to) / size;
}

size_t vfwrite(const void *from, size_t size, size_t count, VFILE *file)
{
   const uint8_t *in = (const uint8_t *)from;
   if (!size || count > SIZE_MAX / size || !file->writes)
      return 0;
   size_t left = size * count;
   while (left)
   {
      // The next byte has to be in the window or right behind it, and there has to be room for it.
      if (file->at < file->start || file->at - file->start > file->bytes || file->at - file->start == kCollect)
         if (!Flush(file))
            break;
      const uint32_t to = (uint32_t)(file->at - file->start);
      const size_t part = left < kCollect - to ? left : kCollect - to;
      memcpy(file->window + to, in, part);
      if (to + part > file->bytes)
         file->bytes = (uint32_t)(to + part);
      file->at += part;
      if (file->at > file->length)
         file->length = file->at;
      in += part;
      left -= part;
   }
   return (size_t)(in - (const uint8_t *)from) / size;
}

int vfseek64(VFILE *file, int64_t offset, int from)
{
   const int64_t base = from == SEEK_SET ? 0 : from == SEEK_CUR ? (int64_t)file->at : (int64_t)file->length;
   if (offset < -base || offset > INT64_MAX - base || (!file->writes && base + offset > (int64_t)file->length))
      return -1;
   file->at = (uint64_t)(base + offset);
   return 0;
}
