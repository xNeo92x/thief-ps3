// Host/guest ABI helpers shared by the embedded OSM runtime.

#include <osm_emu/osm32bridge.h>

#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{

const uint32_t kHeapStep = 0x40000;

bool Fail(std::string *error, const char *message)
{
   if (error)
      *error = message;
   return false;
}

uint32_t Align16(uint32_t size)
{
   if (!size)
      size = 1;
   return (size + 15u) & ~15u;
}

} // namespace

namespace osm32
{

bool ReadStackArgument(const sCpuState &state, const cMemory &memory,
                       unsigned index, uint32_t *value, std::string *error)
{
   const uint64_t address = static_cast<uint64_t>(state.reg[kEsp]) + 4ull +
                            static_cast<uint64_t>(index) * 4ull;
   if (address > 0xffffffffull)
      return Fail(error, "guest stack argument address overflow");
   return memory.Read32(static_cast<uint32_t>(address), value, error);
}

bool ReturnStdcall(sCpuState *state, cMemory *memory, unsigned argumentBytes,
                   uint32_t result, std::string *error)
{
   uint32_t returnAddress;
   if (!memory->Read32(state->reg[kEsp], &returnAddress, error))
      return false;
   const uint64_t newStack = static_cast<uint64_t>(state->reg[kEsp]) + 4ull +
                             argumentBytes;
   if (newStack > 0xffffffffull)
      return Fail(error, "guest stdcall stack overflow");
   state->reg[kEax] = result;
   state->reg[kEsp] = static_cast<uint32_t>(newStack);
   state->eip = returnAddress;
   return true;
}

cGuestHeap::cGuestHeap()
 : m_memory(0),
   m_base(0),
   m_end(0),
   m_mapped(0),
   m_next(0)
{
   std::fill(m_lists, m_lists + kLists, 0u);
}

bool cGuestHeap::Initialize(cMemory *memory, uint32_t base, uint32_t size,
                            std::string *error)
{
   if (!memory || !size)
      return Fail(error, "invalid guest heap configuration");
   const uint64_t end = static_cast<uint64_t>(base) + size;
   if (end > 0x100000000ull)
      return Fail(error, "guest heap wraps the address space");
   const uint32_t first = size < kHeapStep ? size : kHeapStep;
   if (!memory->Map(base, first, kMemRead | kMemWrite, error))
      return false;
   m_memory = memory;
   m_base = base;
   m_end = end;
   m_mapped = static_cast<uint64_t>(base) + first;
   m_next = base;
   m_blocks.clear();
   m_index.assign(first / 16, 0);
   std::fill(m_lists, m_lists + kLists, 0u);
   return true;
}

// Scripts need a small part of their heap, so its memory is added in steps.
bool cGuestHeap::Reserve(uint64_t end, std::string *error)
{
   if (end <= m_mapped)
      return true;
   uint64_t size = (end - m_base + kHeapStep - 1) / kHeapStep * kHeapStep;
   if (size > m_end - m_base)
      size = m_end - m_base;
   if (!m_memory->Grow(m_base, static_cast<uint32_t>(size), error))
      return false;
   m_mapped = m_base + size;
   m_index.resize(static_cast<size_t>(size / 16), 0);
   return true;
}

unsigned cGuestHeap::ListFor(uint32_t capacity)
{
   if (capacity <= kExactLists * 16)
      return capacity / 16 - 1;
   unsigned list = kExactLists;
   for (uint32_t size = kExactLists * 32; size <= capacity && list < kLists - 1; size *= 2)
      ++list;
   return list;
}

cGuestHeap::sBlock *cGuestHeap::TakeFree(unsigned list, uint32_t capacity)
{
   for (uint32_t *link = &m_lists[list]; *link;)
   {
      sBlock &block = m_blocks[*link - 1];
      if (block.capacity >= capacity)
      {
         *link = block.next;
         block.free = false;
         return &block;
      }
      link = &block.next;
   }
   return 0;
}

void cGuestHeap::PutFree(sBlock *block)
{
   uint32_t &first = m_lists[ListFor(block->capacity)];
   block->free = true;
   block->next = first;
   first = static_cast<uint32_t>(block - &m_blocks[0]) + 1;
}

const cGuestHeap::sBlock *cGuestHeap::Find(uint32_t address) const
{
   const uint32_t offset = address - m_base;
   if ((offset & 15) || offset / 16 >= m_index.size() || !m_index[offset / 16])
      return 0;
   return &m_blocks[m_index[offset / 16] - 1];
}

cGuestHeap::sBlock *cGuestHeap::Find(uint32_t address)
{
   return const_cast<sBlock *>(
      static_cast<const cGuestHeap *>(this)->Find(address));
}

uint32_t cGuestHeap::Alloc(uint32_t size, std::string *error)
{
   if (!m_memory)
   {
      Fail(error, "guest heap is not initialized");
      return 0;
   }
   if (size > 0xfffffff0u)
   {
      Fail(error, "guest allocation is too large");
      return 0;
   }
   const uint32_t capacity = Align16(size);
   unsigned list = ListFor(capacity);
   sBlock *reused = TakeFree(list, capacity);
   if (static_cast<uint64_t>(m_next) + capacity > m_end)
      while (!reused && ++list < kLists)
         reused = TakeFree(list, capacity);
   if (reused)
   {
      reused->size = size;
      if (error) error->clear();
      return reused->address;
   }

   if (static_cast<uint64_t>(m_next) + capacity > m_end)
   {
      Fail(error, "guest heap exhausted");
      return 0;
   }
   if (!Reserve(static_cast<uint64_t>(m_next) + capacity, error))
      return 0;
   sBlock block;
   block.address = m_next;
   block.size = size;
   block.capacity = capacity;
   block.next = 0;
   block.free = false;
   m_blocks.push_back(block);
   m_index[(m_next - m_base) / 16] = static_cast<uint32_t>(m_blocks.size());
   m_next += capacity;
   if (error) error->clear();
   return block.address;
}

uint32_t cGuestHeap::Realloc(uint32_t address, uint32_t size,
                             std::string *error)
{
   if (!address)
      return Alloc(size, error);
   if (!size)
   {
      Free(address, error);
      return 0;
   }

   sBlock *old = Find(address);
   if (!old || old->free)
   {
      Fail(error, "guest realloc received an invalid pointer");
      return 0;
   }
   if (size <= old->capacity)
   {
      old->size = size;
      if (error) error->clear();
      return address;
   }

   const uint32_t oldSize = old->size;
   const uint32_t replacement = Alloc(size, error);
   if (!replacement)
      return 0;
   if (oldSize)
   {
      const uint8_t *from = m_memory->Place(address, oldSize, kMemRead);
      if (!from || !m_memory->Load(replacement, from, oldSize, error))
         return 0;
   }
   PutFree(Find(address));
   if (error) error->clear();
   return replacement;
}

bool cGuestHeap::Free(uint32_t address, std::string *error)
{
   if (!address)
      return true;
   sBlock *block = Find(address);
   if (!block || block->free)
   {
      if (error)
      {
         char detail[128];
         snprintf(detail, sizeof(detail),
                  "guest free received invalid pointer 0x%08x", address);
         *error = detail;
      }
      return false;
   }
   PutFree(block);
   if (error) error->clear();
   return true;
}

uint32_t cGuestHeap::GetSize(uint32_t address) const
{
   const sBlock *block = Find(address);
   return block && !block->free ? block->size : 0xffffffffu;
}

int cGuestHeap::DidAlloc(uint32_t address) const
{
   const sBlock *block = Find(address);
   return block && !block->free ? 1 : 0;
}

} // namespace osm32
