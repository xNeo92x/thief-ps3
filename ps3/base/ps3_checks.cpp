// Finds errors of the engine while it runs, in two builds of their own. Both compile
// checks of GCC in that call the functions below. Each place is printed once.
//
// -DPS3_CHECK_ALIGNMENT=ON, accesses through a pointer that does not have the alignment
// of its type: the PS3's processor reads and writes unaligned integers by itself, but an
// unaligned float ends the thread without a message (see docs/ps3-port.md). The emulator
// does not show this.
//
// -DPS3_CHECK_BOUNDS=ON, accesses beyond the end of an array: what lies there is not the
// same as on the PC, where such an error may never have been noticed. And shifts by more
// bits than a number has: the PC's processor takes the count modulo 32, this one does not.
#include "ps3_base.h"

#include <stdio.h>
#include <string.h>

namespace
{

struct sSourceLocation
{
   const char *file;
   uint32_t line;
   uint32_t column;
};

struct sTypeDescriptor
{
   uint16_t kind;
   uint16_t info;
   char name[1];
};

struct sOutOfBounds
{
   sSourceLocation location;
   const sTypeDescriptor *array, *index;
};

struct sShift
{
   sSourceLocation location;
   const sTypeDescriptor *number, *count;
};

struct sTypeMismatch
{
   sSourceLocation location;
   const sTypeDescriptor *type;
   unsigned char logAlignment;
   unsigned char kind;
};

const char *const kKinds[] = {
   "load of", "store to", "reference to", "member access in", "member call on",
   "constructor call on", "downcast of", "downcast of", "upcast of", "cast to virtual base of",
};

constexpr uint32_t kPlaces = 8192; // power of two
const void *volatile s_places[kPlaces];

// The functions that called: tools/ps3/addr2line.sh turns them into lines.
struct sFrame
{
   sFrame *caller;
   uint64_t cr;
   uint64_t link;
};

bool FirstTime(const void *place)
{
   uint32_t slot = (uint32_t)((uintptr_t)place >> 3) * 2654435761u >> 19;
   for (uint32_t i = 0; i < kPlaces; ++i, slot = (slot + 1) & (kPlaces - 1))
   {
      if (s_places[slot] == place)
         return false;
      if (!s_places[slot])
         break;
   }
   s_places[slot] = place;
   return true;
}

void Report(const char *check, const sSourceLocation &location, const char *text, const sFrame *frame)
{
   const char *file = strstr(location.file, "thief-ps3/");
   uint32_t callers[5] = {};
   for (uint32_t i = 0; i < 5 && frame && frame->caller; ++i)
   {
      frame = frame->caller;
      callers[i] = (uint32_t)frame->link;
   }
   Ps3Log("[%s] %s:%u:%u: %s, from %x %x %x %x %x\n", check, file ? file + 10 : location.file,
      location.line, location.column, text, callers[0], callers[1], callers[2], callers[3], callers[4]);
}

void ReportAlignment(const sTypeMismatch *data, uintptr_t address, const sFrame *frame)
{
   if (!address || !(address & ((1u << data->logAlignment) - 1)))
      return; // a null pointer is another check's business
   if (!FirstTime(data))
      return;
   char text[256];
   snprintf(text, sizeof(text), "%s %s at %08x, needs %u",
      data->kind < sizeof(kKinds) / sizeof(kKinds[0]) ? kKinds[data->kind] : "use of",
      data->type->name, (uint32_t)address, 1u << data->logAlignment);
   Report("align", data->location, text, frame);
}

// A number of up to 64 bits as the checks hand it over.
long long Number(const sTypeDescriptor *type, uintptr_t value)
{
   const int bits = 1 << (type->info >> 1);
   if (bits >= 64)
      return (long long)value;
   const uintptr_t low = value & (((uintptr_t)1 << bits) - 1);
   return (type->info & 1) && (low >> (bits - 1)) ? (long long)low - (1ll << bits) : (long long)low;
}

} // namespace

extern "C" void __ubsan_handle_type_mismatch_v1(sTypeMismatch *data, uintptr_t address)
{
   ReportAlignment(data, address, (const sFrame *)__builtin_frame_address(0));
}

extern "C" void __ubsan_handle_type_mismatch_v1_abort(sTypeMismatch *data, uintptr_t address)
{
   ReportAlignment(data, address, (const sFrame *)__builtin_frame_address(0));
}

extern "C" void __ubsan_handle_out_of_bounds(sOutOfBounds *data, uintptr_t index)
{
   if (!FirstTime(data))
      return;
   char text[256];
   snprintf(text, sizeof(text), "index %lld of %s", Number(data->index, index), data->array->name);
   Report("bounds", data->location, text, (const sFrame *)__builtin_frame_address(0));
}

extern "C" void __ubsan_handle_shift_out_of_bounds(sShift *data, uintptr_t, uintptr_t count)
{
   if (!FirstTime(data))
      return;
   char text[256];
   snprintf(text, sizeof(text), "%s shifted by %lld", data->number->name, Number(data->count, count));
   Report("shift", data->location, text, (const sFrame *)__builtin_frame_address(0));
}
