#include "ps3_unpacked.h"

#include <ps3_base.h>
#include <ps3_thread.h>

#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <ppu-lv2.h>
#include <sys/file.h>

#include <zlib.h>

namespace
{

// What is kept of each archive. Nearly half of the two with the models are files
// that only their authors needed. Of the one with the menus it is the fonts and
// the texts: a script can show a message at any time.
struct sKind
{
   const char *archive;
   const char *types[10];
};
#define MODEL_TYPES ".bin", ".cal", ".gif", ".pcx", ".cel", ".tga", ".png", ".dds", ".bmp"
const sKind kKinds[] = {
   {"/motions.crf", {".mc", ".mi"}},
   {"/mesh.crf", {MODEL_TYPES}},
   {"/obj.crf", {MODEL_TYPES}},
   {"/intrface.crf", {".fon", ".str", ".bin"}},
   {"/strings.crf", {".str"}},
};
constexpr int kArchives = 6;
// After the engine (1001): it gets what the engine leaves of the two hardware
// threads.
constexpr int kPriority = 1100;
// Read at a time. The level is being loaded meanwhile, and every read moves the
// head of the disk away from there.
constexpr uint32_t kPart = 1024 * 1024;

struct sEntry
{
   uint32_t header; // where the local header is in the archive
   uint32_t packed;
   uint32_t at;     // in sArchive::data
   uint32_t size;   // 0: could not be unpacked
   uint32_t check;
   uint32_t method;
};

struct sArchive
{
   char name[32];
   const sKind *kind;
   int file;
   s32 fd;
   uint32_t size;
   uint8_t *data;
   uint32_t bytes;
   sEntry *entry;      // in the order of their place
   uint32_t entries;
   uint32_t ready;     // so many of them are unpacked
   uint8_t *buffer;     // a part of the archive
   uint32_t bufferSize;
   uint32_t start, there; // which part
   uint32_t failed;
   float ms;
};

sArchive s_archive[kArchives];
int s_archives;
// One after the other, or the head of the disk would go back and forth.
ps3::cLock s_turn(false);

// Zip files are little-endian.
uint32_t Get16(const uint8_t *from)
{
   return from[0] | (uint32_t)from[1] << 8;
}

uint32_t Get32(const uint8_t *from)
{
   return Get16(from) | Get16(from + 2) << 16;
}

bool ReadAt(const sArchive &archive, uint32_t offset, void *to, uint32_t size)
{
   u64 position, bytes = 0;
   return sysLv2FsLSeek64(archive.fd, offset, 0, &position) == 0 &&
      sysLv2FsRead(archive.fd, to, size, &bytes) == 0 && bytes == size;
}

int Compare(const void *a, const void *b)
{
   const uint32_t first = ((const sEntry *)a)->header, second = ((const sEntry *)b)->header;
   return first < second ? -1 : first > second;
}

bool IsNeeded(const sKind &kind, const char *name, uint32_t length)
{
   for (const char *type : kind.types)
      if (type && length > strlen(type) && !strncasecmp(name + length - strlen(type), type, strlen(type)))
         return true;
   return false;
}

// Fills the list of entries from the archive's directory.
bool ReadDirectory(sArchive &archive)
{
   constexpr uint32_t kEnd = 22;
   uint8_t end[kEnd];
   // The archives of the game have no comment after the last record.
   if (archive.size < kEnd || !ReadAt(archive, archive.size - kEnd, end, kEnd) || Get32(end) != 0x06054b50)
      return false;
   const uint32_t count = Get16(end + 10), size = Get32(end + 12), offset = Get32(end + 16);
   if (!count || offset > archive.size || size > archive.size - offset)
      return false;
   archive.bufferSize = kPart;
   uint8_t *directory = (uint8_t *)malloc(size);
   archive.entry = (sEntry *)malloc(count * sizeof(sEntry));
   bool good = directory && archive.entry && ReadAt(archive, offset, directory, size);
   uint32_t at = 0;
   for (uint32_t i = 0; good && i < count; ++i)
   {
      const uint8_t *record = directory + at;
      if (at + 46 > size || Get32(record) != 0x02014b50)
      {
         good = false;
         break;
      }
      const uint32_t length = Get16(record + 28);
      const uint32_t next = at + 46 + length + Get16(record + 30) + Get16(record + 32);
      if (next > size)
      {
         good = false;
         break;
      }
      at = next;
      if (!IsNeeded(*archive.kind, (const char *)record + 46, length))
         continue;
      sEntry &entry = archive.entry[archive.entries++];
      entry.method = Get16(record + 10);
      entry.check = Get32(record + 16);
      entry.packed = Get32(record + 20);
      entry.size = Get32(record + 24);
      entry.header = Get32(record + 42);
      // The header, the name and what else can be before the data
      const uint32_t needed = entry.packed + 30 + length + 256;
      if (needed > archive.bufferSize)
         archive.bufferSize = needed;
   }
   free(directory);
   if (!good)
      return false;
   qsort(archive.entry, archive.entries, sizeof(sEntry), Compare);
   for (uint32_t i = 0; i < archive.entries; ++i)
   {
      archive.entry[i].at = archive.bytes;
      archive.bytes += (archive.entry[i].size + 15) & ~15u;
   }
   return true;
}

// The archive from this place on, at least so many bytes. NULL: not there.
uint8_t *Part(sArchive &archive, uint32_t offset, uint32_t size)
{
   if (size > archive.size - offset)
      size = archive.size - offset;
   if (offset < archive.start || offset + size > archive.start + archive.there)
   {
      const uint32_t left = archive.size - offset;
      archive.start = offset;
      archive.there = left < archive.bufferSize ? left : archive.bufferSize;
      if (size > archive.there || !ReadAt(archive, offset, archive.buffer, archive.there))
      {
         archive.there = 0;
         return NULL;
      }
   }
   return archive.buffer + (offset - archive.start);
}

bool Unpack(sArchive &archive, const sEntry &entry)
{
   uint8_t *to = archive.data + entry.at;
   uint8_t *header = Part(archive, entry.header, 30);
   if (!header || Get32(header) != 0x04034b50)
      return false;
   const uint32_t start = 30 + Get16(header + 26) + Get16(header + 28);
   header = Part(archive, entry.header, start + entry.packed);
   if (!header || entry.header + start + entry.packed > archive.start + archive.there)
      return false;
   if (entry.method == 0 && entry.packed == entry.size)
      memcpy(to, header + start, entry.size);
   else if (entry.method == 8)
   {
      z_stream stream{};
      stream.next_in = header + start;
      stream.avail_in = entry.packed;
      stream.next_out = to;
      stream.avail_out = entry.size;
      if (inflateInit2(&stream, -15) != Z_OK)
         return false;
      const int result = inflate(&stream, Z_FINISH);
      inflateEnd(&stream);
      if (result != Z_STREAM_END || stream.total_out != entry.size)
         return false;
   }
   else
      return false;
   return crc32(0, to, entry.size) == entry.check;
}

void Report(const sArchive &archive)
{
   Ps3Log("[unpacked] %s: %u of %u files, %.1f MB, %u failed, %.0f ms\n", archive.name, (unsigned)archive.ready,
      (unsigned)archive.entries, (double)archive.bytes / 1048576.0, (unsigned)archive.failed, archive.ms);
}

void Work(void *argument)
{
   sArchive &archive = *(sArchive *)argument;
   s_turn.Lock();
   const uint64_t start = Ps3Ticks();
   for (uint32_t i = 0; i < archive.entries; ++i)
   {
      if (!Unpack(archive, archive.entry[i]))
      {
         archive.entry[i].size = 0; // the engine does it itself
         ++archive.failed;
      }
      __atomic_store_n(&archive.ready, i + 1, __ATOMIC_RELEASE);
   }
   sysLv2FsClose(archive.fd);
   free(archive.buffer);
   archive.buffer = NULL;
   archive.ms = Ps3TicksToMs(Ps3Ticks() - start);
   Report(archive);
   s_turn.Unlock();
}

} // namespace

void Ps3UnpackedOpen(int file, const char *path, uint64_t size)
{
   const sKind *kind = NULL;
   for (const sKind &each : kKinds)
   {
      const size_t length = strlen(each.archive);
      if (strlen(path) > length && !strcasecmp(path + strlen(path) - length, each.archive))
         kind = &each;
   }
   if (!kind || s_archives == kArchives || size >> 32)
      return;
   const char *name = kind->archive + 1;
   sArchive &archive = s_archive[s_archives];
   memset(&archive, 0, sizeof(archive));
   strncpy(archive.name, name, sizeof(archive.name) - 1);
   archive.kind = kind;
   archive.file = file;
   archive.size = (uint32_t)size;
   if (sysLv2FsOpen(path, SYS_O_RDONLY, &archive.fd, 0, NULL, 0) != 0)
      return;
   if (ReadDirectory(archive))
   {
      archive.data = (uint8_t *)memalign(128, archive.bytes);
      archive.buffer = (uint8_t *)malloc(archive.bufferSize);
      if (archive.data && archive.buffer && ps3::StartThread(Work, &archive, kPriority, 32768, "unpack"))
      {
         ++s_archives;
         return;
      }
   }
   Ps3Log("[unpacked] %s is left to the engine\n", name);
   free(archive.entry);
   free(archive.data);
   free(archive.buffer);
   sysLv2FsClose(archive.fd);
}

const void *Ps3UnpackedFind(int file, uint32_t header, uint32_t size)
{
   for (int i = 0; i < s_archives; ++i)
   {
      const sArchive &archive = s_archive[i];
      if (archive.file != file)
         continue;
      uint32_t first = 0, end = __atomic_load_n(&archive.ready, __ATOMIC_ACQUIRE);
      while (first < end)
      {
         const uint32_t middle = (first + end) / 2;
         const sEntry &entry = archive.entry[middle];
         if (entry.header == header)
            return entry.size && entry.size == size ? archive.data + entry.at : NULL;
         if (entry.header < header)
            first = middle + 1;
         else
            end = middle;
      }
   }
   return NULL;
}

void Ps3UnpackedReport(void)
{
   for (int i = 0; i < s_archives; ++i)
      Report(s_archive[i]);
}
