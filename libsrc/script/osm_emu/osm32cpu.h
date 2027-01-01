// Portable IA-32 interpreter for legacy OSM modules.

#ifndef __OSM32CPU_H
#define __OSM32CPU_H

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace osm32
{

enum eRegister
{
   kEax,
   kEcx,
   kEdx,
   kEbx,
   kEsp,
   kEbp,
   kEsi,
   kEdi,
   kRegisterCount
};

enum eMemoryAccess
{
   kMemRead = 1,
   kMemWrite = 2,
   kMemExecute = 4
};

// The scripts' stack.
const uint32_t kStackBase = 0x70000000;
const uint32_t kStackSize = 0x00100000;

// Numbers in guest memory are little-endian and may be unaligned.
typedef uint32_t __attribute__((aligned(1), may_alias)) tGuest32;
typedef uint16_t __attribute__((aligned(1), may_alias)) tGuest16;

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
inline uint32_t Get32(const uint8_t *p) { return __builtin_bswap32(*reinterpret_cast<const tGuest32 *>(p)); }
inline uint16_t Get16(const uint8_t *p) { return __builtin_bswap16(*reinterpret_cast<const tGuest16 *>(p)); }
inline void Put32(uint8_t *p, uint32_t value) { *reinterpret_cast<tGuest32 *>(p) = __builtin_bswap32(value); }
inline void Put16(uint8_t *p, uint16_t value) { *reinterpret_cast<tGuest16 *>(p) = __builtin_bswap16(value); }
#else
inline uint32_t Get32(const uint8_t *p) { return *reinterpret_cast<const tGuest32 *>(p); }
inline uint16_t Get16(const uint8_t *p) { return *reinterpret_cast<const tGuest16 *>(p); }
inline void Put32(uint8_t *p, uint32_t value) { *reinterpret_cast<tGuest32 *>(p) = value; }
inline void Put16(uint8_t *p, uint16_t value) { *reinterpret_cast<tGuest16 *>(p) = value; }
#endif

struct sCpuState
{
   uint32_t reg[kRegisterCount];
   uint32_t eip;
   uint32_t eflags;
   double x87[8];
   unsigned x87Depth;
   uint16_t x87Status;
   uint16_t x87Control;

   sCpuState();
};

// Guest memory. There is one region at most in each 256 MB of the address
// space, so that the upper four bits of an address find it.
class cMemory
{
public:
   struct sSlot
   {
      uint8_t *bytes;
      uint32_t base;
      uint32_t last; // the highest offset of four bytes
   };

   struct sWrite
   {
      uint8_t *bytes;
      unsigned size;
      uint8_t before[8];
      uint8_t after[8];
   };
   typedef std::vector<sWrite> tLog;

   cMemory();
   cMemory(cMemory &&) = default;
   cMemory &operator=(cMemory &&) = default;

   bool Map(uint32_t base, uint32_t size, unsigned access, std::string *error);
   // Enlarges the region that starts at base to size bytes.
   bool Grow(uint32_t base, uint32_t size, std::string *error);
   bool Load(uint32_t address, const void *source, size_t size, std::string *error);
   // Load copies bytes; numbers have to go through this in guest byte order.
   bool LoadVector(uint32_t address, const float source[3], std::string *error);

   bool Read8(uint32_t address, uint8_t *value, std::string *error) const;
   bool Read16(uint32_t address, uint16_t *value, std::string *error) const;
   bool Read32(uint32_t address, uint32_t *value, std::string *error) const;
   bool Read64(uint32_t address, uint64_t *value, std::string *error) const;
   bool Write8(uint32_t address, uint8_t value, std::string *error);
   bool Write16(uint32_t address, uint16_t value, std::string *error);
   bool Write32(uint32_t address, uint32_t value, std::string *error);
   bool Write64(uint32_t address, uint64_t value, std::string *error);
   bool Fetch8(uint32_t address, uint8_t *value, std::string *error) const;

   // Where size bytes at a guest address are, 0 if they don't exist or don't
   // allow this access.
   uint8_t *Place(uint32_t address, size_t size, unsigned access) const
   {
      const unsigned index = address >> 28;
      const uint32_t offset = address - m_slots[index].base;
      const sRegion &region = m_regions[index];
      if (offset >= region.size || size > region.size - offset ||
          (region.access & access) != access)
         return 0;
      return m_slots[index].bytes + offset;
   }

   // The whole region around an address.
   bool GetRegion(uint32_t address, unsigned access, const uint8_t **bytes,
                  uint32_t *base, uint32_t *size) const;

   // By the upper four bits of the address.
   const sSlot *Slots() const { return m_slots; }

   // Writes are noted here until this is called with 0.
   void SetLog(tLog *log) { m_log = log; }

private:
   struct sRegion
   {
      uint32_t size;
      unsigned access;
      std::vector<uint8_t> bytes;
   };

   void SetSlot(unsigned index, uint32_t base);
   uint8_t *PlaceWrite(uint32_t address, size_t size);

   sSlot m_slots[16];
   sRegion m_regions[16];
   tLog *m_log;
};

class iHostCalls
{
public:
   virtual ~iHostCalls() {}
   virtual bool Handles(uint32_t address) const = 0;
   virtual bool Invoke(uint32_t address, sCpuState *state, cMemory *memory,
                       std::string *error) = 0;
};

class cCore;

class cCpu
{
public:
   enum eRunResult
   {
      kRunStopped,
      kRunFault,
      kRunLimit
   };

   cCpu();
   ~cCpu();
   cCpu &operator=(cCpu &&other);

   cMemory &Memory() { return m_memory; }
   const cMemory &Memory() const { return m_memory; }
   sCpuState &State() { return m_state; }
   const sCpuState &State() const { return m_state; }
   void SetHostCalls(iHostCalls *host) { m_host = host; }

   bool Push32(uint32_t value, std::string *error);
   bool Pop32(uint32_t *value, std::string *error);
   // One instruction, decoded and run.
   bool Step(std::string *error);
   eRunResult Run(uint32_t stopAddress, uint64_t instructionLimit,
                  std::string *error);

private:
   struct sDecodedRM
   {
      bool isRegister;
      unsigned reg;
      uint32_t address;
   };

   bool Fetch8(uint8_t *value, std::string *error);
   bool Fetch16(uint16_t *value, std::string *error);
   bool Fetch32(uint32_t *value, std::string *error);
   bool DecodeRM(uint8_t modrm, sDecodedRM *operand, unsigned *regField,
                 std::string *error);
   bool ReadRM32(const sDecodedRM &operand, uint32_t *value,
                 std::string *error) const;
   bool WriteRM32(const sDecodedRM &operand, uint32_t value,
                  std::string *error);
   bool ReadRM16(const sDecodedRM &operand, uint16_t *value,
                 std::string *error) const;
   bool WriteRM16(const sDecodedRM &operand, uint16_t value,
                  std::string *error);
   bool ReadRM8(const sDecodedRM &operand, uint8_t *value,
                std::string *error) const;
   bool WriteRM8(const sDecodedRM &operand, uint8_t value,
                 std::string *error);
   uint8_t ReadReg8(unsigned reg) const;
   void WriteReg8(unsigned reg, uint8_t value);

   void SetLogicFlags(uint32_t result);
   void SetLogicFlags16(uint16_t result);
   void SetLogicFlags8(uint8_t result);
   void SetAddFlags(uint32_t left, uint32_t right, uint32_t result);
   void SetAdcFlags(uint32_t left, uint32_t right, bool carry,
                    uint32_t result);
   void SetAddFlags16(uint16_t left, uint16_t right, uint16_t result);
   void SetAddFlags8(uint8_t left, uint8_t right, uint8_t result);
   void SetAdcFlags8(uint8_t left, uint8_t right, bool carry,
                     uint8_t result);
   void SetSubFlags(uint32_t left, uint32_t right, uint32_t result);
   void SetSbbFlags(uint32_t left, uint32_t right, bool borrow,
                    uint32_t result);
   void SetSubFlags16(uint16_t left, uint16_t right, uint16_t result);
   void SetSubFlags8(uint8_t left, uint8_t right, uint8_t result);
   void SetSbbFlags8(uint8_t left, uint8_t right, bool borrow,
                     uint8_t result);
   void SetIncFlags(uint32_t before, uint32_t result);
   void SetDecFlags(uint32_t before, uint32_t result);
   bool Condition(unsigned condition) const;
   void AddContext(uint32_t instructionAddress, std::string *error) const;

   cMemory m_memory;
   sCpuState m_state;
   iHostCalls *m_host;
   std::unique_ptr<cCore> m_core; // the same instructions, decoded beforehand
};

} // namespace osm32

#endif // __OSM32CPU_H
