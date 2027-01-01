#include "ps3_ahead.h"
#include "ps3_unpacked.h"

#include <ps3_base.h>
#include <ps3_thread.h>

#include <malloc.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <ppu-lv2.h>
#include <sys/file.h>

namespace
{

constexpr uint32_t kBlockSize = 32768;
constexpr uint32_t kBlocks = 512; // 16 MB
constexpr uint32_t kBuckets = 1024;
constexpr int kFiles = 48;
constexpr uint32_t kStreamBlocks = 3; // read ahead of a stream
constexpr uint32_t kTogether = 16;    // read at once of a file that is read as a whole
// Before the engine (1001): the thread sleeps nearly all the time.
constexpr int kPriority = 900;

enum eState : uint8_t
{
   kEmpty,
   kWanted,  // in the queue
   kReading,
   kReady
};

struct sBlock
{
   uint32_t index;   // in the file, in blocks
   uint32_t used;    // when, in reads
   uint32_t bytes;   // less than a block at the end of the file
   int16_t file;
   int16_t next;     // in the same bucket
   eState state;
   bool stream;
};

// Who reads. Each has a descriptor of its own for every file, because a
// descriptor has one position.
enum eReader
{
   kThread,
   kGame,
   kReaders
};

struct sFile
{
   char path[256];
   s32 fd[kReaders];
   uint64_t size;
   bool whole;
};

ps3::cLock s_lock(false);
ps3::cLock s_gameLock(false); // for the descriptors of kGame; never taken before s_lock is free
ps3::cCondition s_work;    // for the thread: there is something in the queue
ps3::cCondition s_arrived; // for the game

uint8_t *s_memory;
uint8_t *s_together; // kTogether blocks, behind the others
sBlock s_block[kBlocks];
int16_t s_bucket[kBuckets];
uint16_t s_queue[2 * kBlocks]; // a block can be in it twice: see Work()
uint32_t s_queueStart, s_queued;
uint32_t s_clock;
sFile s_file[kFiles];
int s_files;

struct sCounters
{
   uint32_t reads, waits, requested, blocks;
   uint64_t bytes, waitTicks, longestTicks, diskTicks;
};
sCounters s_counters;
bool s_trace;

class cGuard
{
public:
   cGuard() { s_lock.Lock(); }
   ~cGuard() { s_lock.Unlock(); }
};

int16_t &Bucket(int file, uint32_t index)
{
   return s_bucket[(index * 31u + (uint32_t)file * 397u) % kBuckets];
}

sBlock *Find(int file, uint32_t index)
{
   for (int16_t i = Bucket(file, index); i >= 0; i = s_block[i].next)
      if (s_block[i].index == index && s_block[i].file == file)
         return &s_block[i];
   return NULL;
}

// The block is ready and will be empty.
void Forget(sBlock *block)
{
   int16_t *link = &Bucket(block->file, block->index);
   while (&s_block[*link] != block)
      link = &s_block[*link].next;
   *link = block->next;
   block->state = kEmpty;
}

// Takes the block that has not been used for the longest time.
sBlock *Take(int file, uint32_t index)
{
   sBlock *oldest = NULL;
   uint32_t age = 0;
   for (sBlock &block : s_block)
   {
      if (block.state == kEmpty)
      {
         oldest = &block;
         break;
      }
      if (block.state == kReady && (!oldest || s_clock - block.used > age))
      {
         oldest = &block;
         age = s_clock - block.used;
      }
   }
   if (!oldest)
      return NULL;
   if (oldest->state != kEmpty)
      Forget(oldest);
   oldest->index = index;
   oldest->file = (int16_t)file;
   oldest->used = s_clock;
   oldest->bytes = 0;
   oldest->stream = false;
   int16_t &bucket = Bucket(file, index);
   oldest->next = bucket;
   bucket = (int16_t)(oldest - s_block);
   return oldest;
}

// Puts the blocks into the queue that are not there.
void Want(int file, uint32_t first, uint32_t last, bool stream)
{
   const uint32_t end = (uint32_t)((s_file[file].size + kBlockSize - 1) / kBlockSize);
   for (uint32_t index = first; index <= last && index < end; ++index)
   {
      sBlock *block = Find(file, index);
      if (!block)
      {
         block = s_queued < 2 * kBlocks ? Take(file, index) : NULL;
         if (!block)
            return;
         block->state = kWanted;
         s_queue[(s_queueStart + s_queued++) % (2 * kBlocks)] = (uint16_t)(block - s_block);
         ++s_counters.requested;
         s_work.NotifyOne();
      }
      block->used = s_clock;
      if (stream)
         block->stream = true;
   }
}

uint64_t ReadPart(const sFile &file, eReader reader, uint64_t offset, void *to, uint32_t size)
{
   u64 position, bytes = 0;
   if (sysLv2FsLSeek64(file.fd[reader], offset, 0, &position) != 0 ||
       sysLv2FsRead(file.fd[reader], to, size, &bytes) != 0)
      return 0;
   return bytes;
}

// The block is not in the queue, or the thread has just taken it out.
void ReadFromDisk(sBlock *block, eReader reader)
{
   const sFile &file = s_file[block->file];
   const uint64_t offset = (uint64_t)block->index * kBlockSize;
   uint8_t *to = s_memory + (size_t)(block - s_block) * kBlockSize;
   const uint64_t start = Ps3Ticks();
   block->state = kReading;
   s_lock.Unlock();
   if (reader == kGame)
      s_gameLock.Lock();
   const uint64_t bytes = ReadPart(file, reader, offset, to, kBlockSize);
   if (reader == kGame)
      s_gameLock.Unlock();
   s_lock.Lock();
   block->bytes = (uint32_t)bytes;
   block->state = kReady;
   s_counters.diskTicks += Ps3Ticks() - start;
   ++s_counters.blocks;
   s_arrived.NotifyAll();
}

sBlock *FromQueue()
{
   sBlock *block = &s_block[s_queue[s_queueStart]];
   s_queueStart = (s_queueStart + 1) % (2 * kBlocks);
   --s_queued;
   return block;
}

// Reads a block of a file that is read as a whole together with those that follow in the queue. The disk
// takes nearly as long for one of them as for all.
void ReadTogether(sBlock *first)
{
   sBlock *blocks[kTogether] = {first};
   uint32_t count = 1;
   while (count < kTogether && s_queued)
   {
      sBlock *next = &s_block[s_queue[s_queueStart]];
      if (next->state != kWanted || next->file != first->file || next->index != first->index + count)
         break;
      blocks[count++] = FromQueue();
   }
   const sFile &file = s_file[first->file];
   const uint64_t start = Ps3Ticks();
   for (uint32_t i = 0; i < count; ++i)
      blocks[i]->state = kReading;
   s_lock.Unlock();
   const uint64_t bytes = ReadPart(file, kThread, (uint64_t)first->index * kBlockSize, s_together, count * kBlockSize);
   for (uint32_t i = 0; i < count; ++i)
      memcpy(s_memory + (size_t)(blocks[i] - s_block) * kBlockSize, s_together + i * kBlockSize, kBlockSize);
   s_lock.Lock();
   for (uint32_t i = 0; i < count; ++i)
   {
      const uint64_t before = (uint64_t)i * kBlockSize;
      blocks[i]->bytes = bytes <= before ? 0 : bytes - before < kBlockSize ? (uint32_t)(bytes - before) : kBlockSize;
      blocks[i]->state = kReady;
   }
   s_counters.diskTicks += Ps3Ticks() - start;
   s_counters.blocks += count;
   s_arrived.NotifyAll();
}

void Work(void *)
{
   s_lock.Lock();
   for (;;)
   {
      while (!s_queued)
         s_work.Wait(s_lock, 0);
      sBlock *block = FromQueue();
      if (block->state != kWanted)
         continue; // the game was faster
      if (s_file[block->file].whole)
         ReadTogether(block);
      else
         ReadFromDisk(block, kThread);
   }
}

} // namespace

void Ps3AheadInit(void)
{
   s_memory = (uint8_t *)memalign(4096, (kBlocks + kTogether) * kBlockSize);
   if (!s_memory)
      return;
   s_together = s_memory + kBlocks * kBlockSize;
   memset(s_bucket, 0xff, sizeof(s_bucket));
   if (!ps3::StartThread(Work, NULL, kPriority, 16384, "read ahead"))
   {
      free(s_memory);
      s_memory = NULL;
   }
}

int Ps3AheadFile(const char *path)
{
   const size_t length = strlen(path);
   if (!s_memory || length < 4 || length >= sizeof(s_file[0].path))
      return -1;
   // A mission consists of up to 1,800 blocks, which are read in any order. With a seek of the disk for
   // each of them that took most of the time of loading.
   const char *type = path + length - 4;
   const bool whole = !strcasecmp(type, ".mis") || !strcasecmp(type, ".gam");
   if (!whole && strcasecmp(type, ".crf"))
      return -1;
   cGuard guard;
   for (int i = 0; i < s_files; ++i)
      if (!strcmp(s_file[i].path, path))
      {
         if (whole)
            Want(i, 0, (uint32_t)(s_file[i].size / kBlockSize), false);
         return i;
      }
   if (s_files == kFiles)
      return -1;
   sFile &file = s_file[s_files];
   sysFSStat stat;
   if (sysLv2FsOpen(path, SYS_O_RDONLY, &file.fd[kThread], 0, NULL, 0) != 0)
      return -1;
   if (sysLv2FsOpen(path, SYS_O_RDONLY, &file.fd[kGame], 0, NULL, 0) != 0)
   {
      sysLv2FsClose(file.fd[kThread]);
      return -1;
   }
   if (sysLv2FsFStat(file.fd[kThread], &stat) != 0)
   {
      sysLv2FsClose(file.fd[kThread]);
      sysLv2FsClose(file.fd[kGame]);
      return -1;
   }
   strcpy(file.path, path);
   file.size = stat.st_size;
   file.whole = whole;
   if (whole)
      Want(s_files, 0, (uint32_t)(file.size / kBlockSize), false);
   else
      Ps3UnpackedOpen(s_files, path, file.size);
   return s_files++;
}

uint64_t Ps3AheadSize(int file)
{
   return s_file[file].size;
}

void Ps3AheadRequest(int file, uint64_t offset, uint32_t size, int stream)
{
   if (file < 0 || !size)
      return;
   cGuard guard;
   Want(file, (uint32_t)(offset / kBlockSize), (uint32_t)((offset + size - 1) / kBlockSize), stream != 0);
}

int Ps3AheadReady(int file, uint64_t offset, uint32_t size)
{
   if (file < 0 || !size)
      return 1;
   cGuard guard;
   const uint32_t last = (uint32_t)((offset + size - 1) / kBlockSize);
   for (uint32_t index = (uint32_t)(offset / kBlockSize); index <= last; ++index)
   {
      const sBlock *block = Find(file, index);
      if (block && block->state != kReady)
         return 0;
   }
   return 1;
}

long Ps3AheadRead(int file, uint64_t offset, void *data, size_t size)
{
   uint8_t *to = (uint8_t *)data;
   cGuard guard;
   ++s_counters.reads;
   ++s_clock;
   while (size && offset < s_file[file].size)
   {
      const uint32_t index = (uint32_t)(offset / kBlockSize);
      const uint32_t at = (uint32_t)(offset % kBlockSize);
      sBlock *block = Find(file, index);
      if (!block || block->state != kReady)
      {
         // Too late: now the game has to wait.
         const uint64_t start = Ps3Ticks();
         do
         {
            // A file that is read as a whole comes from its beginning to its end. To go to another place
            // in between would only take longer.
            if (block && (block->state == kReading || (block->state == kWanted && s_file[file].whole)))
               s_arrived.Wait(s_lock, 0);
            else if (block || (block = Take(file, index)) != NULL)
               ReadFromDisk(block, kGame);
            else
               return -1;
            block = Find(file, index);
         }
         while (!block || block->state != kReady);
         const uint64_t ticks = Ps3Ticks() - start;
         ++s_counters.waits;
         s_counters.waitTicks += ticks;
         if (ticks > s_counters.longestTicks)
            s_counters.longestTicks = ticks;
         if (s_trace)
            Ps3Log("[disk] %.1f ms for %s at %u\n", Ps3TicksToMs(ticks), strrchr(s_file[file].path, '/') + 1,
               (unsigned)offset);
      }
      block->used = s_clock;
      if (block->stream)
      {
         block->stream = false;
         Want(file, index + 1, index + kStreamBlocks, true);
      }
      if (at >= block->bytes)
      {
         // The disk has not given it. Another read tries again.
         Forget(block);
         if (to == data)
            return -1;
         break;
      }
      const size_t part = size < block->bytes - at ? size : block->bytes - at;
      memcpy(to, s_memory + (size_t)(block - s_block) * kBlockSize + at, part);
      to += part;
      offset += part;
      size -= part;
   }
   s_counters.bytes += (uint64_t)(to - (uint8_t *)data);
   return (long)(to - (uint8_t *)data);
}

void Ps3AheadReport(const char *arguments)
{
   cGuard guard;
   if (*arguments)
      s_trace = atoi(arguments) != 0;
   Ps3Log("[disk] %u reads of %.1f MB, the game waited %u times, %.1f ms (longest %.1f); %u blocks requested, "
          "%u read, %.1f ms each\n",
      (unsigned)s_counters.reads, (double)s_counters.bytes / 1048576.0, (unsigned)s_counters.waits,
      Ps3TicksToMs(s_counters.waitTicks), Ps3TicksToMs(s_counters.longestTicks), (unsigned)s_counters.requested,
      (unsigned)s_counters.blocks, s_counters.blocks ? Ps3TicksToMs(s_counters.diskTicks) / s_counters.blocks : 0.0);
   s_counters = sCounters();
   Ps3UnpackedReport();
}
