// Host/guest ABI helpers shared by the embedded OSM runtime.

#ifndef __OSM32BRIDGE_H
#define __OSM32BRIDGE_H

#include <osm_emu/osm32cpu.h>

#include <cstdint>
#include <string>
#include <vector>

namespace osm32
{

bool ReadStackArgument(const sCpuState &state, const cMemory &memory,
                       unsigned index, uint32_t *value, std::string *error);
bool ReturnStdcall(sCpuState *state, cMemory *memory, unsigned argumentBytes,
                   uint32_t result, std::string *error);

// The scripts allocate and free hundreds of blocks per message. A block keeps
// its capacity for ever; once free, it waits in the list for that capacity.
class cGuestHeap
{
public:
   cGuestHeap();

   bool Initialize(cMemory *memory, uint32_t base, uint32_t size,
                   std::string *error);
   uint32_t Alloc(uint32_t size, std::string *error);
   uint32_t Realloc(uint32_t address, uint32_t size, std::string *error);
   bool Free(uint32_t address, std::string *error);
   uint32_t GetSize(uint32_t address) const;
   int DidAlloc(uint32_t address) const;

private:
   struct sBlock
   {
      uint32_t address;
      uint32_t size;
      uint32_t capacity;
      uint32_t next; // in the list of free blocks: index + 1
      bool free;
   };

   // Lists for 16, 32, ... 1024 bytes, then one for each power of two.
   enum { kExactLists = 64, kLists = kExactLists + 24 };
   static unsigned ListFor(uint32_t capacity);
   sBlock *TakeFree(unsigned list, uint32_t capacity);
   void PutFree(sBlock *block);

   sBlock *Find(uint32_t address);
   const sBlock *Find(uint32_t address) const;

   bool Reserve(uint64_t end, std::string *error);

   cMemory *m_memory;
   uint32_t m_base;
   uint64_t m_end;
   uint64_t m_mapped; // the memory up to here exists
   uint32_t m_next;
   std::vector<sBlock> m_blocks;
   std::vector<uint32_t> m_index; // for each 16 bytes: index + 1 of the block that starts there
   uint32_t m_lists[kLists];
};

} // namespace osm32

#endif // __OSM32BRIDGE_H
