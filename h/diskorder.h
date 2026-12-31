// The byte order of the data files.
//
// Missions, savegames, models and most other files hold their values in
// little-endian order, often as whole structures. A big-endian machine (the
// PS3) converts them when it reads or writes them. DiskOrder() does it in place,
// for values that have just been read; DiskOrderBytes() also for writing.
//
// Numbers are converted by their size. A structure needs a table of its fields.
// tools/ps3/disktables.py makes the tables from the compiler's debug
// information (ps3/engine/disk_tables.c); a missing one is a linker error.
// Where a table cannot do it (unions), a function DiskOrderFields(T &, int direction) does.
//
// On a little-endian machine all of this does nothing.
#ifndef __DISKORDER_H
#define __DISKORDER_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <types.h> // DARK_BIG_ENDIAN

#ifdef __cplusplus
extern "C" {
#endif

enum
{
   kDisk16,   // "count" values of 2 bytes in a row
   kDisk32,
   kDisk64,
   kDiskBits  // a bit field: "count" bits, starting with "bit" of the byte
};

// The direction matters for bit fields only.
enum
{
   kDiskRead,
   kDiskWrite
};

typedef struct sDiskField
{
   uint32_t offset; // bytes from the start of the structure
   uint16_t count;
   uint8_t kind;
   uint8_t bit;
} sDiskField;

typedef struct sDiskTable
{
   uint32_t size;   // of the structure
   uint32_t fields;
   const sDiskField *field;
   const char *name;
} sDiskTable;

void DiskOrder16(void *data, size_t count);
void DiskOrder32(void *data, size_t count);
void DiskOrder64(void *data, size_t count);
// Structures in a row. The last one may be cut off: only its fields that lie
// completely within "bytes" are converted.
void DiskOrderStructs(void *data, size_t bytes, const sDiskTable *table, size_t size, int direction);

// Converts data whose type is known only elsewhere (DiskOrderAs<type>).
typedef void (*tDiskOrderFunc)(void *data, size_t bytes, int direction);

#ifdef __cplusplus
}
#endif

// Single values.
static inline uint16_t DiskValue16(uint16_t value)
{
#ifdef DARK_BIG_ENDIAN
   return (uint16_t)(value >> 8 | value << 8);
#else
   return value;
#endif
}

static inline uint32_t DiskValue32(uint32_t value)
{
#ifdef DARK_BIG_ENDIAN
   return __builtin_bswap32(value);
#else
   return value;
#endif
}

static inline float DiskFloat(const void *data)
{
   union { uint32_t bits; float number; } value;
   memcpy(&value, data, sizeof(value));
   value.bits = DiskValue32(value.bits);
   return value.number;
}

// Structures in C: DISK_ORDER(mds_model, pointer, count). The type has to be a
// name without spaces.
#ifdef DARK_BIG_ENDIAN
#ifdef __cplusplus
#define DISK_TABLE_LINKAGE extern "C"
#else
#define DISK_TABLE_LINKAGE extern
#endif
#define DISK_TABLE(type) DISK_TABLE_LINKAGE const sDiskTable DiskTable_##type
#define DISK_ORDER(type, pointer, count) \
   DiskOrderStructs((pointer), (size_t)(count) * sizeof(type), &DiskTable_##type, sizeof(type), kDiskRead)
#else
#define DISK_TABLE(type) struct sDiskNoTable
#define DISK_ORDER(type, pointer, count) ((void)0)
#define DiskOrder16(data, count) ((void)0)
#define DiskOrder32(data, count) ((void)0)
#define DiskOrder64(data, count) ((void)0)
#endif

#ifdef __cplusplus

#include <type_traits>

// Defined in ps3/engine/disk_tables.c for every type that is used.
template <class T> struct sDiskTableOf
{
   static const sDiskTable table;
};

namespace dark_disk
{

template <class T, class = void> struct sHasFields : std::false_type {};
template <class T>
struct sHasFields<T, std::void_t<decltype(DiskOrderFields(std::declval<T &>(), 0))>> : std::true_type {};

} // namespace dark_disk

// Converts the values in "bytes" bytes.
template <class T> inline void DiskOrderBytes(T *data, size_t bytes, int direction)
{
#ifdef DARK_BIG_ENDIAN
   typedef typename std::remove_cv<typename std::remove_all_extents<T>::type>::type tValue;
   static_assert(!std::is_pointer<tValue>::value, "a pointer has no meaning in a file");
   static_assert(!std::is_void<tValue>::value, "the type of the data has to be known");
   if constexpr (std::is_arithmetic<tValue>::value || std::is_enum<tValue>::value)
   {
      if constexpr (sizeof(tValue) == 2)
         DiskOrder16((void *)data, bytes / 2);
      else if constexpr (sizeof(tValue) == 4)
         DiskOrder32((void *)data, bytes / 4);
      else if constexpr (sizeof(tValue) == 8)
         DiskOrder64((void *)data, bytes / 8);
      else
         static_assert(sizeof(tValue) == 1, "unknown size");
   }
   else if constexpr (dark_disk::sHasFields<tValue>::value)
   {
      tValue *value = (tValue *)data;
      for (size_t i = 0; i < bytes / sizeof(tValue); ++i)
         DiskOrderFields(value[i], direction);
   }
   else
      DiskOrderStructs((void *)data, bytes, &sDiskTableOf<tValue>::table, sizeof(tValue), direction);
#else
   (void)data;
   (void)bytes;
#endif
   (void)direction;
}

template <class T> inline void DiskOrder(T *data, size_t count = 1)
{
   DiskOrderBytes(data, count * sizeof(T), kDiskRead);
}

// The same as a tDiskOrderFunc.
template <class T> void DiskOrderAs(void *data, size_t bytes, int direction)
{
   DiskOrderBytes((T *)data, bytes, direction);
}

// True if values of this type look the same in both orders.
template <class T> struct sDiskPlain
{
#ifdef DARK_BIG_ENDIAN
   static constexpr bool value = sizeof(typename std::remove_all_extents<T>::type) == 1;
#else
   static constexpr bool value = true;
#endif
};

// A copy of some data for writing.
class cDiskCopy
{
public:
   cDiskCopy(const void *data, size_t bytes);
   ~cDiskCopy();

   char *Data() { return m_data; }

private:
   cDiskCopy(const cDiskCopy &);
   cDiskCopy &operator=(const cDiskCopy &);

   alignas(16) char m_small[256];
   char *m_data;
};

// Reads through raw(void *buffer, size_t bytes), which returns the bytes read.
template <class T, class tRaw> inline long DiskRead(T *data, long bytes, tRaw raw)
{
   const long got = (long)raw((void *)data, bytes);
   if (got > 0)
      DiskOrderBytes(data, (size_t)got, kDiskRead);
   return got;
}

// Writes a converted copy through raw(const void *buffer, size_t bytes).
template <class T, class tRaw> inline long DiskWrite(const T *data, long bytes, tRaw raw)
{
   if (sDiskPlain<T>::value || bytes <= 0)
      return (long)raw((const void *)data, bytes);
   typedef typename std::remove_cv<T>::type tValue;
   cDiskCopy copy((const void *)data, (size_t)bytes);
   DiskOrderBytes((tValue *)(void *)copy.Data(), (size_t)bytes, kDiskWrite);
   return (long)raw((const void *)copy.Data(), bytes);
}

// Loads or saves through a function "int func(void *context, void *buf, size_t
// size)". The call looks like one of the plain function, but knows the type of
// the data and converts it.
class cDiskContextMover
{
public:
   typedef int (*tRaw)(void *context, void *buf, size_t size);

   constexpr cDiskContextMover() = default;
   static constexpr cDiskContextMover Reader(tRaw raw) { return cDiskContextMover(raw, false); }
   static constexpr cDiskContextMover Writer(tRaw raw) { return cDiskContextMover(raw, true); }

   template <class T> int operator()(void *context, T *buf, size_t size) const
   {
      if (m_writing)
         return (int)DiskWrite(buf, (long)size, [=, this](const void *p, long n) {
            return (long)m_raw(context, const_cast<void *>(p), (size_t)n);
         });
      return (int)DiskRead(buf, (long)size, [=, this](void *p, long n) {
         return (long)m_raw(context, p, (size_t)n);
      });
   }

private:
   constexpr cDiskContextMover(tRaw raw, bool writing) : m_raw(raw), m_writing(writing) {}

   tRaw m_raw = nullptr;
   bool m_writing = false;
};

#endif // __cplusplus

#endif // __DISKORDER_H
