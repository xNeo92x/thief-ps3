// Finds unaligned accesses in a build with -DPS3_CHECK_ALIGNMENT=ON.
//
// The PS3's processor reads and writes unaligned integers by itself, but an
// unaligned float ends the thread without a message (see docs/ps3-port.md).
// The emulator does not show this. The check compiles GCC's -fsanitize=alignment
// in, which calls the functions below before every access through a pointer that
// does not have the alignment of its type. Each place is printed once.
#include "ps3_base.h"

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
const sTypeMismatch *volatile s_places[kPlaces];

// The functions that called: tools/ps3/addr2line.sh turns them into lines.
struct sFrame
{
   sFrame *caller;
   uint64_t cr;
   uint64_t link;
};

void Report(const sTypeMismatch *data, uintptr_t address, const sFrame *frame)
{
   if (!address || !(address & ((1u << data->logAlignment) - 1)))
      return; // a null pointer is another check's business
   uint32_t slot = (uint32_t)((uintptr_t)data >> 3) * 2654435761u >> 19;
   for (uint32_t i = 0; i < kPlaces; ++i, slot = (slot + 1) & (kPlaces - 1))
   {
      if (s_places[slot] == data)
         return;
      if (!s_places[slot])
         break;
   }
   s_places[slot] = data;
   const char *file = strstr(data->location.file, "thief-ps3/");
   uint32_t callers[5] = {};
   for (uint32_t i = 0; i < 5 && frame && frame->caller; ++i)
   {
      frame = frame->caller;
      callers[i] = (uint32_t)frame->link;
   }
   Ps3Log("[align] %s:%u:%u: %s %s at %08x, needs %u, from %x %x %x %x %x\n",
      file ? file + 10 : data->location.file, data->location.line, data->location.column,
      data->kind < sizeof(kKinds) / sizeof(kKinds[0]) ? kKinds[data->kind] : "use of",
      data->type->name, (uint32_t)address, 1u << data->logAlignment,
      callers[0], callers[1], callers[2], callers[3], callers[4]);
}

} // namespace

extern "C" void __ubsan_handle_type_mismatch_v1(sTypeMismatch *data, uintptr_t address)
{
   Report(data, address, (const sFrame *)__builtin_frame_address(0));
}

extern "C" void __ubsan_handle_type_mismatch_v1_abort(sTypeMismatch *data, uintptr_t address)
{
   Report(data, address, (const sFrame *)__builtin_frame_address(0));
}
