// See diskorder.h.
#include <diskorder.h>

#include <stdio.h>
#include <stdlib.h>

#ifdef DARK_BIG_ENDIAN

namespace
{

// The data may lie at any address.
typedef uint16_t tU16 __attribute__((aligned(1), may_alias));
typedef uint32_t tU32 __attribute__((aligned(1), may_alias));
typedef uint64_t tU64 __attribute__((aligned(1), may_alias));

// In a little-endian structure the first bit field starts at the lowest bit of
// the first byte, in a big-endian one at the highest.
uint64_t ReadBits(const uint8_t *data, uint32_t bit, uint32_t width, bool disk)
{
   uint64_t value = 0;
   for (uint32_t i = 0; i < width; ++i)
   {
      const uint32_t position = bit + i;
      const uint8_t byte = data[position >> 3];
      if (disk)
         value |= (uint64_t)(byte >> (position & 7) & 1) << i;
      else
         value = value << 1 | (byte >> (7 - (position & 7)) & 1);
   }
   return value;
}

void WriteBits(uint8_t *data, uint32_t bit, uint32_t width, uint64_t value, bool disk)
{
   for (uint32_t i = 0; i < width; ++i)
   {
      const uint32_t position = bit + i;
      const uint32_t shift = disk ? position & 7 : 7 - (position & 7);
      const uint32_t set = (uint32_t)(value >> (disk ? i : width - 1 - i)) & 1;
      data[position >> 3] = (uint8_t)((data[position >> 3] & ~(1u << shift)) | set << shift);
   }
}

} // namespace

extern "C" void DiskOrder16(void *data, size_t count)
{
   tU16 *value = (tU16 *)data;
   for (size_t i = 0; i < count; ++i)
      value[i] = __builtin_bswap16(value[i]);
}

extern "C" void DiskOrder32(void *data, size_t count)
{
   tU32 *value = (tU32 *)data;
   for (size_t i = 0; i < count; ++i)
      value[i] = __builtin_bswap32(value[i]);
}

extern "C" void DiskOrder64(void *data, size_t count)
{
   tU64 *value = (tU64 *)data;
   for (size_t i = 0; i < count; ++i)
      value[i] = __builtin_bswap64(value[i]);
}

// All bit fields of a row are read before the first one is written.
static void OrderBits(uint8_t *data, const sDiskField *field, uint32_t count, bool fromDisk)
{
   constexpr uint32_t kMost = 64;
   uint64_t value[kMost];
   if (count > kMost)
      abort();
   for (uint32_t i = 0; i < count; ++i)
      value[i] = ReadBits(data + field[i].offset, field[i].bit, field[i].count, fromDisk);
   for (uint32_t i = 0; i < count; ++i)
      WriteBits(data + field[i].offset, field[i].bit, field[i].count, value[i], !fromDisk);
}

extern "C" void DiskOrderStructs(void *data, size_t bytes, const sDiskTable *table, size_t size, int direction)
{
   if (table->size != size)
   {
      fprintf(stderr, "disk table of %s: %u instead of %u bytes, run tools/ps3/disktables.py\n", table->name,
         (unsigned)table->size, (unsigned)size);
      abort();
   }
   uint8_t *start = (uint8_t *)data;
   for (; bytes; start += size)
   {
      const size_t limit = bytes < size ? bytes : size;
      for (uint32_t i = 0; i < table->fields; ++i)
      {
         const sDiskField &field = table->field[i];
         uint8_t *place = start + field.offset;
         if (field.kind == kDiskBits)
         {
            uint32_t last = i;
            while (last + 1 < table->fields && table->field[last + 1].kind == kDiskBits)
               ++last;
            const sDiskField &end = table->field[last];
            if (end.offset + (end.bit + end.count + 7u) / 8 <= limit)
               OrderBits(start, &field, last - i + 1, direction == kDiskRead);
            i = last;
            continue;
         }
         const uint32_t width = 2u << field.kind;
         uint32_t count = field.count;
         if (field.offset >= limit)
            continue;
         if (field.offset + count * width > limit)
            count = (uint32_t)(limit - field.offset) / width;
         if (field.kind == kDisk16)
            DiskOrder16(place, count);
         else if (field.kind == kDisk32)
            DiskOrder32(place, count);
         else
            DiskOrder64(place, count);
      }
      bytes -= limit;
   }
}

#endif // DARK_BIG_ENDIAN

cDiskCopy::cDiskCopy(const void *data, size_t bytes)
{
   m_data = bytes <= sizeof(m_small) ? m_small : (char *)malloc(bytes);
   if (m_data == NULL)
   {
      fprintf(stderr, "Out of memory for a copy of %lu bytes\n", (unsigned long)bytes);
      abort();
   }
   memcpy(m_data, data, bytes);
}

cDiskCopy::~cDiskCopy()
{
   if (m_data != m_small)
      free(m_data);
}
